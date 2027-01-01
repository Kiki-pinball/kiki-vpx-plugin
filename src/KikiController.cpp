// license:GPLv3+

#include "KikiController.h"

#include "KikiCommon.h"
#include "KikiPlugin.h"
#include "KikiRuntime.h"
#include "KikiTopper.h"
#include "KikiVersion.h"

#include "game_library/GameInstallation.h"

#include <kiki/kiki_runtime.h>

#include <cstring>
#include <format>
#include <string>
#include <vector>

namespace Kiki {
namespace {

using std::string;

/* core.vbs sizes SolCallback/SolPrevState to this many drivers and its
 * dispatch loop indexes them unguarded, so ChangedSolenoids must not hand it
 * a higher manual number. */
constexpr int VPM_SOLENOID_LIMIT = 68;

PSC_ARRAY1(Kiki_IntArray, int32, 0)
// VPX's COM-to-script array converter supports native int, but not int32.
// Keep the existing output arrays unchanged and use this type for inputs.
PSC_ARRAY1(Kiki_SwitchInputArray, int, 0)
PSC_ARRAY1(Kiki_ByteArray, uint8, 0)
PSC_ARRAY2(Kiki_ChangeArray, int32, 0, 0)
// All uint32 durations are exact in a double, including values above INT32_MAX.
PSC_ARRAY2(Kiki_CoilEventArray, double, 0, 0)
PSC_ARRAY2(Kiki_SystemSignalArray, double, 0, 0)

#define PSC_VAR_SET_Kiki_SystemSignalArray(variant, value) (variant).vArray = (value)

#define PSC_VAR_SET_Kiki_CoilEventArray(variant, value) PSC_VAR_SET_array2(Kiki_CoilEventArray, variant, value)
#define PSC_VAR_Kiki_SwitchInputArray(variant) PSC_VAR_array1(int, variant)
#define PSC_VAR_SET_Kiki_IntArray(variant, value) PSC_VAR_SET_array1(Kiki_IntArray, variant, value)
#define PSC_VAR_SET_Kiki_ByteArray(variant, value) PSC_VAR_SET_array1(Kiki_ByteArray, variant, value)
#define PSC_VAR_SET_Kiki_ChangeArray(variant, value) PSC_VAR_SET_array2(Kiki_ChangeArray, variant, value)

std::vector<std::vector<int>> ChangesToArray(const std::vector<OutputChange>& changes)
{
	std::vector<std::vector<int>> rows;
	rows.reserve(changes.size());
	for (const OutputChange& change : changes)
		rows.push_back({ change.number, change.value });
	return rows;
}

class Controller final {
public:
	PSC_IMPLEMENT_REFCOUNT()
	Controller() { Runtime().SetCoilEventsEnabled(false); }

	/* core.vbs compares this numerically, so it must parse as a number. */
	std::string GetVersion() const
	{
		return std::format("{:02}{:02}{:02}{:04}",
			KIKI_PLUGIN_VERSION_MAJOR, KIKI_PLUGIN_VERSION_MINOR, KIKI_PLUGIN_VERSION_PATCH,
			KIKI_PLUGIN_REVISION);
	}
	std::string GetGameName() const
	{
		if (!m_gameName.empty())
			return m_gameName;
		std::string derived;
		if (kiki::game_library::installationIdFromProfileId(
		        m_profileId.c_str(), &derived, nullptr))
			return derived;
		return "kiki";
	}
	void SetGameName(const std::string& name)
	{
		m_gameName = name;
		SetControllerGameName(name);
	}
	std::string GetProfileId() const { return m_profileId; }
	void SetProfileId(const std::string& id)
	{
		m_profileId = id;
		m_switchProfile = id;
		m_spikeProfile = UsesDirectLaunch(id);

		SetControllerProfileId(id);
	}
	bool GetRunning() const { return Runtime().Running(); }
	std::string GetSystemCatalog() const { return m_profileId.empty() ? std::string{} : Runtime().SystemCatalog(m_profileId); }
	bool SetSystemContact(const std::string& symbol, bool active) {
		return !m_profileId.empty() && Runtime().SetSystemContact(symbol, active, m_profileId);
	}
	bool GetFastFlippersRequested() const { return FastFlippersRequested(); }
	void ConfigureFastFlippers(bool available) { SetFastFlippersControlsAvailable(available); }
	int GetSwitchRule(int switchId, int driverId) const { return Runtime().SwitchRule(switchId, driverId); }
	// Table_Paused and Table_UnPaused request a pause through the runtime.
	bool GetPause() const { return m_paused; }
	void SetPause(bool paused)
	{
		// Allow a matching resume even if the preference changed while paused.
		if (m_paused == paused || (paused && !PauseWithVPX())) return;
		m_paused = paused;
		(void)Runtime().SetPaused(paused);
	}
	/* core.vbs low-latency sync hook; accepted but unused until the runtime
	 * grows a pacing input. Present so HasTimeFence probing stays consistent. */
	double GetTimeFence() const { return m_timeFence; }
	void SetTimeFence(double fence) { m_timeFence = fence; }

	bool GetSwitch(int number) const { return Runtime().SwitchState(number) != 0; }
	void SetSwitch(int number, bool closed)
	{
		if (number >= 0)
			Runtime().QueueSwitch(uint32_t(number), closed);
	}
	void DOF(int number, int value) { BroadcastFeedbackEvent('E', number, value); }
	void LogWarning(const std::string& message) { LOGW("Table script: " + message); }
	int GetLamp(int number) const { return Runtime().Lamp(number); }
	int GetSolenoid(int number) const { return Runtime().Solenoid(number); }
	int GetGIString(int number) const { return Runtime().GI(number); }
	std::vector<int> GetSwitches() const { return Runtime().Switches(); }
	std::vector<int> GetLamps() const { return Runtime().Lamps(); }
	std::vector<int> GetSolenoids() const { return Runtime().Solenoids(); }
	std::vector<int> GetGIStrings() const { return Runtime().GIStrings(); }

	std::vector<std::vector<int>> GetChangedLamps() { return ChangesToArray(Runtime().DrainChangedLamps()); }
	/* The queue core.vbs drains when UseSolenoids is set: [driver, level
	 * 0..255]. Drivers past core.vbs's callback table are left out so its
	 * unguarded dispatch loop cannot index out of range; a table reaches those
	 * through Solenoid(n) (the loader's KikiAddSolenoid does that). */
	std::vector<std::vector<int>> GetChangedSolenoids()
	{
		std::vector<OutputChange> changes = Runtime().DrainChangedSolenoids();
		std::vector<std::vector<int>> rows;
		rows.reserve(changes.size());
		for (const OutputChange& change : changes) {
			if (change.number > VPM_SOLENOID_LIMIT) {
				if (!m_solenoidLimitWarned) {
					m_solenoidLimitWarned = true;
					LOGW(std::format("driver {} is beyond core.vbs's SolCallback table (0..{}) and is "
						"not dispatched through ChangedSolenoids; register it with KikiAddSolenoid "
						"(further drivers are not reported)", change.number, VPM_SOLENOID_LIMIT));
				}
				continue;
			}
			rows.push_back({ change.number, change.value });
		}
		return rows;
	}
	bool GetCoilEventsEnabled() const { return Runtime().CoilEventsEnabled(); }
	void SetCoilEventsEnabled(bool enabled) { Runtime().SetCoilEventsEnabled(enabled); }
	double GetCoilEventDrops() const { return Runtime().CoilEventDrops(); }
	std::vector<std::vector<double>> GetCoilEvents()
	{
		std::vector<std::vector<double>> rows;
		for (const CoilEvent& event : Runtime().DrainCoilEvents())
			rows.push_back({ double(event.number), double(event.value), double(event.durationMs), double(event.flags) });
		return rows;
	}
	std::vector<std::vector<int>> GetChangedGIStrings() { return ChangesToArray(Runtime().DrainChangedGI()); }
	ScriptArray* GetSystemSignals()
	{
		// Swap storage with the producer. Script conversion runs after
		// releasing the signal lock, with a separate buffer per caller.
		thread_local std::vector<kiki_host_signal> signals;
		if (!signals.capacity()) signals.reserve(512);
		Runtime().DrainSystemSignals(signals);
		// VPX maps a null array to the declared empty SAFEARRAY. Most
		// physics polls have no signals, so avoid a heap round trip there.
		if (signals.empty()) return nullptr;

		// Same layout and lifetime as PSC_VAR_SET_array2. Every row has
		// nine fields, so write directly without zeroing or staging a copy.
		constexpr unsigned columns = 9;
		constexpr size_t header = sizeof(ScriptArray) + 2 * sizeof(unsigned int);
		auto* storage = new uint8_t[header + signals.size() * columns * sizeof(double)];
		auto* array = reinterpret_cast<ScriptArray*>(storage);
		array->Release = [](ScriptArray* me) { delete[] reinterpret_cast<uint8_t*>(me); };
		array->lengths[0] = static_cast<unsigned>(signals.size());
		array->lengths[1] = columns;
		auto* out = reinterpret_cast<uint8_t*>(&array->lengths[2]);
		for (const auto& signal : signals) {
			const double row[columns] = { double(signal.kind), double(signal.controller), double(signal.number), double(signal.flags),
				signal.level, signal.speed, signal.acceleration, signal.deceleration, double(signal.timestamp_us) };
			std::memcpy(out, row, sizeof(row));
			out += sizeof(row);
		}
		return array;
	}
	bool MotionFeedback(int axis, double position, bool homeSensor)
	{
		return axis >= 0 && Runtime().QueueMotionFeedback(uint32_t(axis), position, homeSensor);
	}
	/* Position-controlled mechanisms. VPinMAME called these servos and tables
	 * poll them as ChangedServos, so the machine's motors are published here:
	 * each row is [manual id, signed position]. */
	std::vector<std::vector<int>> GetChangedServos() { return ChangesToArray(Runtime().DrainChangedMotors()); }
	int GetServo(int number) const { return Runtime().Motor(number); }

	/* VPinMAME's DMD readback. A machine without a dot matrix reports none
	 * rather than converting its LCD on every poll. */
	int GetRawDmdWidth() const
	{
		return Runtime().DisplayIsDotMatrix() ? int(Runtime().DisplayWidth()) : 0;
	}
	int GetRawDmdHeight() const
	{
		return Runtime().DisplayIsDotMatrix() ? int(Runtime().DisplayHeight()) : 0;
	}
	std::vector<uint8_t> GetRawDmdPixels() const
	{
		return Runtime().DisplayIsDotMatrix() ? Runtime().DmdLuminancePercent()
		                                      : std::vector<uint8_t>();
	}
	std::vector<int> GetRawDmdColoredPixels() const
	{
		return Runtime().DisplayIsDotMatrix() ? Runtime().DmdGrayPixels()
		                                      : std::vector<int>();
	}

	void Run(int) { Run(); }
	void Run()
	{
		std::string error;
		if (!StartGame(&error, &m_switchProfile)) {
			LOGE("Kiki runtime start failed: " + error);
			PSC_FAIL("Kiki runtime start failed: %s", error.c_str());
			return;
		}
		m_spikeProfile = UsesDirectLaunch(m_switchProfile);
		LogCabinetMap();
	}
	void Stop() { StopGame(); }
	void ConfigureDisplayRegions(const std::string& json)
	{
		std::string error;
		if (!Runtime().ConfigureDisplayRegions(json, &error)) {
			PSC_FAIL("ConfigureDisplayRegions: %s", error.c_str());
			return;
		}
		SetProjectionControlsAvailable(!json.empty());
	}
	void ConfigureSecondScreen(bool available) { SetSecondScreenControlsAvailable(available); }
	int GetProjectionBrightness() const { return ProjectionBrightnessPercent(); }
	bool GetSecondScreenPreviewEnabled() const { return SecondScreenPreviewEnabled(); }
	int GetSecondScreenXPercent() const { return SecondScreenXPercent(); }
	int GetSecondScreenYPercent() const { return SecondScreenYPercent(); }
	int GetSecondScreenSizeIndex() const { return SecondScreenSizeIndex(); }
	int GetTopperPreviewState() const { return TopperPreviewState(); }
	void SetTopperPreviewState(int state) { Kiki::SetTopperPreviewState(state); }

	void SetSwitchById(const std::string& manualId, bool closed)
	{
		Runtime().QueueSwitchId(manualId, closed);
	}
	void SetSwitchBatch(const std::vector<int>& ids, const std::vector<int>& closed)
	{
		if (!Runtime().QueueSwitchBatch(ids, closed))
			PSC_FAIL("SetSwitchBatch requires equal nonempty numeric arrays, unique IDs, and 0/1 states");
	}
	bool GetSwitchById(const std::string& manualId) const
	{
		return Runtime().SwitchStateId(manualId);
	}
	bool GetRuntimeSwitchState(const std::string& manualId) const
	{
		return Runtime().RuntimeSwitchStateId(manualId);
	}
	DiagnosticRows GetStartDiagnostics() const { return Runtime().StartDiagnostics(); }
	std::vector<int> GetProfileProbe(const std::string& tag) const { return Runtime().ProfileProbe(tag); }
	DiagnosticRows GetEventQueueDiagnostics() const { return Runtime().EventQueueDiagnostics(); }
	/* A momentary switch is closed by the pump thread and released by it
	 * after the hold; PulseMs is the hold used when a call gives none. */
	int GetPulseMs() const { return m_pulseMs; }
	void SetPulseMs(int holdMs)
	{
		if (ValidPulse("PulseMs", holdMs))
			m_pulseMs = holdMs;
	}
	void PulseSwitchById(const std::string& manualId) { PulseSwitchById(manualId, m_pulseMs); }
	void PulseSwitchById(const std::string& manualId, int holdMs)
	{
		if (!ValidPulse("PulseSwitchById", holdMs))
			return;
		Runtime().QueueSwitchId(manualId, true, uint64_t(holdMs));
	}
	void PulseSwitch(int number) { PulseSwitch(number, m_pulseMs); }
	void PulseSwitch(int number, int holdMs)
	{
		if (number < 0 || !ValidPulse("PulseSwitch", holdMs))
			return;
		Runtime().QueueSwitch(uint32_t(number), true, uint64_t(holdMs));
	}
	void QueueQrScan(const std::string& payload)
	{
		std::string error;
		if (!Runtime().QueueQrScan(payload, &error))
			PSC_FAIL("QR scan failed: %s", error.c_str());
	}

	/* The manual id of a cabinet switch by its role ("start", "coin1",
	 * "service_select", "flipper_left", ...), read from the machine profile's
	 * role tags so a table never has to carry the numbers. Empty when the
	 * profile has no switch in that role. Stern lookup is available when
	 * ProfileId is known. Inferred profiles and native inventories resolve after Run. */
	std::string CabinetSwitch(const std::string& role)
	{
		if (!m_spikeProfile) return Runtime().SystemCabinetSwitch(m_profileId, role);
		for (const CabinetRole& entry : CABINET_ROLES)
			if (role == entry.name)
				return FindSwitchRole(entry.role);
		return {};
	}

	/* core.vbs's vpmShowOptions opens the VPinMAME window; kiki has none. */
	void ShowOptsDialog(int) {}

private:
	static bool ValidPulse(const char* what, int holdMs)
	{
		if (holdMs < 20 || holdMs > 5000) {
			PSC_FAIL("%s hold out of range: %d", what, holdMs);
			return false;
		}
		return true;
	}

	struct CabinetRole {
		const char* name;
		kiki_switch_role_t role;
	};
	static constexpr CabinetRole CABINET_ROLES[] = {
		{ "start", KIKI_SWITCH_ROLE_START },
		{ "tournament", KIKI_SWITCH_ROLE_TOURNAMENT },
		{ "tilt", KIKI_SWITCH_ROLE_TILT },
		{ "slam", KIKI_SWITCH_ROLE_SLAM_TILT },
		{ "coin1", KIKI_SWITCH_ROLE_COIN_1 },
		{ "coin2", KIKI_SWITCH_ROLE_COIN_2 },
		{ "coin3", KIKI_SWITCH_ROLE_COIN_3 },
		{ "coin4", KIKI_SWITCH_ROLE_COIN_4 },
		{ "coin5", KIKI_SWITCH_ROLE_COIN_5 },
		{ "coin6", KIKI_SWITCH_ROLE_COIN_6 },
		{ "service_select", KIKI_SWITCH_ROLE_SERVICE_SELECT },
		{ "service_plus", KIKI_SWITCH_ROLE_SERVICE_PLUS },
		{ "service_minus", KIKI_SWITCH_ROLE_SERVICE_MINUS },
		{ "service_back", KIKI_SWITCH_ROLE_SERVICE_BACK },
		{ "flipper_left", KIKI_SWITCH_ROLE_FLIPPER_LOWER_LEFT },
		{ "flipper_right", KIKI_SWITCH_ROLE_FLIPPER_LOWER_RIGHT },
		{ "flipper_upper_left", KIKI_SWITCH_ROLE_FLIPPER_UPPER_LEFT },
		{ "flipper_upper_right", KIKI_SWITCH_ROLE_FLIPPER_UPPER_RIGHT },
		{ "lockbar", KIKI_SWITCH_ROLE_LOCKBAR },
	};

	std::string FindSwitchRole(kiki_switch_role_t role, std::string* name = nullptr) const
	{
		// Independent systems use their own package index for cabinet roles.
		if (!m_spikeProfile) {
			for (const CabinetRole& entry : CABINET_ROLES)
				if (role == entry.role) return Runtime().SystemCabinetSwitch(m_profileId, entry.name, name);
			return {};
		}
		kiki_machine_switch_info_t info;
		memset(&info, 0, sizeof(info));
		info.struct_size = sizeof(info);
		if (kiki_host_spike_switch_role(m_switchProfile.c_str(), role, &info, sizeof(info)) != KIKI_STATUS_OK ||
		    !info.manual_id_utf8)
			return {};
		if (name)
			*name = info.name_utf8 ? info.name_utf8 : "";
		return info.manual_id_utf8;
	}

	void LogCabinetMap() const
	{
		std::string missing;
		for (const CabinetRole& entry : CABINET_ROLES) {
			std::string name;
			const std::string id = FindSwitchRole(entry.role, &name);
			if (id.empty()) {
				missing += missing.empty() ? entry.name : ", "s + entry.name;
				continue;
			}
			LOGI(std::format("Cabinet {} is switch {} ({})", entry.name, id, name));
		}
		if (!missing.empty())
			LOGI("Cabinet roles with no switch in this profile: " + missing);
	}

	std::string m_gameName;
	std::string m_profileId;
	std::string m_switchProfile;
	bool m_spikeProfile = false;

	bool m_paused = false;
	double m_timeFence = 0.;
	int m_pulseMs = 60;
	bool m_solenoidLimitWarned = false;
};

PSC_CLASS_START(Kiki_Controller, Controller)
	PSC_PROP_R(string, Version)
	PSC_PROP_RW(string, GameName)
	PSC_PROP_RW(string, ProfileId)
	PSC_PROP_R(int, ProjectionBrightness)
	PSC_PROP_R(bool, SecondScreenPreviewEnabled)
	PSC_PROP_R(int, SecondScreenXPercent)
	PSC_PROP_R(int, SecondScreenYPercent)
	PSC_PROP_R(int, SecondScreenSizeIndex)
	PSC_PROP_RW(int, TopperPreviewState)
	PSC_PROP_RW(bool, Pause)
	PSC_PROP_RW(double, TimeFence)
	PSC_PROP_RW(int, PulseMs)
	PSC_PROP_R(bool, Running)
	PSC_PROP_RW_ARRAY1(bool, Switch, int)
	PSC_PROP_R_ARRAY1(int, Lamp, int)
	PSC_PROP_R_ARRAY1(int, Solenoid, int)
	PSC_PROP_R_ARRAY1(int, GIString, int)
	PSC_PROP_R(Kiki_IntArray, Switches)
	PSC_PROP_R(Kiki_IntArray, Lamps)
	PSC_PROP_R(Kiki_IntArray, Solenoids)
	PSC_PROP_R(Kiki_IntArray, GIStrings)
	PSC_PROP_R(Kiki_ChangeArray, ChangedLamps)
	PSC_PROP_R(Kiki_ChangeArray, ChangedSolenoids)
	PSC_PROP_RW(bool, CoilEventsEnabled)
	PSC_PROP_R(Kiki_CoilEventArray, CoilEvents)
	PSC_PROP_R(double, CoilEventDrops)
	PSC_PROP_R(Kiki_SystemSignalArray, SystemSignals)
	PSC_PROP_R(string, SystemCatalog)
	PSC_FUNCTION2(bool, SetSystemContact, string, bool)
	PSC_FUNCTION3(bool, MotionFeedback, int, double, bool)
	PSC_PROP_R(Kiki_ChangeArray, ChangedGIStrings)
	PSC_PROP_R(Kiki_ChangeArray, ChangedServos)
	PSC_PROP_R_ARRAY1(int, Servo, int)
	PSC_PROP_R(int, RawDmdWidth)
	PSC_PROP_R(int, RawDmdHeight)
	PSC_PROP_R(Kiki_ByteArray, RawDmdPixels)
	PSC_PROP_R(Kiki_IntArray, RawDmdColoredPixels)
	PSC_FUNCTION0(void, Run)
	PSC_FUNCTION1(void, Run, int)
	PSC_FUNCTION0(void, Stop)
	PSC_FUNCTION1(void, ShowOptsDialog, int)
	PSC_FUNCTION2(void, SetSwitchById, string, bool)
	PSC_FUNCTION2(void, SetSwitchBatch, Kiki_SwitchInputArray, Kiki_SwitchInputArray)
	PSC_FUNCTION1(bool, GetSwitchById, string)
	PSC_FUNCTION1(bool, GetRuntimeSwitchState, string)
	PSC_FUNCTION0(Kiki_ChangeArray, GetStartDiagnostics)
	PSC_FUNCTION1(Kiki_IntArray, GetProfileProbe, string)
	PSC_PROP_R(bool, FastFlippersRequested)
	PSC_FUNCTION2(int, GetSwitchRule, int, int)
	PSC_FUNCTION0(Kiki_ChangeArray, GetEventQueueDiagnostics)
	PSC_FUNCTION1(void, PulseSwitchById, string)
	PSC_FUNCTION2(void, PulseSwitchById, string, int)
	PSC_FUNCTION1(void, PulseSwitch, int)
	PSC_FUNCTION2(void, PulseSwitch, int, int)
	PSC_FUNCTION1(void, QueueQrScan, string)
	PSC_FUNCTION1(void, ConfigureDisplayRegions, string)
	PSC_FUNCTION1(void, ConfigureSecondScreen, bool)
	PSC_FUNCTION1(void, ConfigureFastFlippers, bool)
	PSC_FUNCTION1(string, CabinetSwitch, string)
	PSC_FUNCTION2(void, DOF, int, int)
	PSC_FUNCTION1(void, LogWarning, string)
PSC_CLASS_END()

} // namespace

void RegisterControllerScriptClass(ScriptablePluginAPI* api, uint32_t endpointId)
{
	auto classReg = [api](ScriptClassDef* scd) { api->RegisterScriptClass(scd); };
	auto arrayReg = [api](ScriptArrayDef* sad) { api->RegisterScriptArrayType(sad); };
	RegisterKiki_IntArray(arrayReg);
	RegisterKiki_SwitchInputArray(arrayReg);
	RegisterKiki_ByteArray(arrayReg);
	RegisterKiki_ChangeArray(arrayReg);
	RegisterKiki_CoilEventArray(arrayReg);
	RegisterKiki_SystemSignalArray(arrayReg);
	RegisterKiki_Controller(classReg);
	if (Kiki_Controller_SCD->name.id == 0)
		LOGE("Another plugin already registered the Kiki.Controller script class; "
			"remove any older kiki plugin from the VPX plugins folder"s);
	Kiki_Controller_SCD->CreateObject = []() {
		ContributeScript();
		return static_cast<void*>(new Controller());
	};
	api->SubmitTypeLibrary(endpointId);
	api->SetCOMObjectOverride("Kiki.Controller", Kiki_Controller_SCD);
}

void UnregisterControllerScriptClass(ScriptablePluginAPI* api)
{
	api->SetCOMObjectOverride("Kiki.Controller", nullptr);
	auto classUnreg = [api](ScriptClassDef* scd) { api->UnregisterScriptClass(scd); };
	auto arrayUnreg = [api](ScriptArrayDef* sad) { api->UnregisterScriptArrayType(sad); };
	UnregisterKiki_Controller(classUnreg);
	UnregisterKiki_CoilEventArray(arrayUnreg);
	UnregisterKiki_SystemSignalArray(arrayUnreg);
	UnregisterKiki_ChangeArray(arrayUnreg);
	UnregisterKiki_ByteArray(arrayUnreg);
	UnregisterKiki_IntArray(arrayUnreg);
	UnregisterKiki_SwitchInputArray(arrayUnreg);
}

} // namespace Kiki
