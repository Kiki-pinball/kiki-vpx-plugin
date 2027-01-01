// license:GPLv3+
#include "KikiCommon.h"
#include "KikiController.h"
#include "KikiDiagnostics.h"
#include "KikiPlugin.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace {
void Check(bool condition, const char* message)
{
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}
ScriptClassDef* controllerClass = nullptr;
std::map<std::string, ScriptArrayDef*> arrayTypes;
}

namespace Kiki {
LPI_IMPLEMENT_CPP;
void PSCOnError(unsigned int, const char*, ...) { Check(false, "unexpected script error"); }
KikiRuntime& Runtime() { static KikiRuntime runtime; return runtime; }
bool PauseWithVPX() { return true; }
bool FastFlippersRequested() { return false; }
int testProjectionBrightness = 100;
int ProjectionBrightnessPercent() { return testProjectionBrightness; }
bool testSecondScreenPreview = false;
bool SecondScreenPreviewEnabled() { return testSecondScreenPreview; }
int testSecondScreenX = 1, testSecondScreenY = 58;
int SecondScreenXPercent() { return testSecondScreenX; }
int SecondScreenYPercent() { return testSecondScreenY; }
int testSecondScreenSize = 1;
int SecondScreenSizeIndex() { return testSecondScreenSize; }
bool testProjectionAvailable = false, testSecondScreenAvailable = false;
void SetProjectionControlsAvailable(bool value) { testProjectionAvailable = value; }
void SetSecondScreenControlsAvailable(bool value) { testSecondScreenAvailable = value; }
void SetFastFlippersControlsAvailable(bool) {}
bool StartGame(std::string*, std::string*) { Check(false, "diagnostics must not start a game"); return false; }
void StopGame() { Runtime().Stop(); }
int testPreview = -1;
int TopperPreviewState() { return testPreview; }
void SetTopperPreviewState(int state) { testPreview = state; }
void ContributeScript() {}
void SetControllerGameName(const std::string&) {}
void SetControllerProfileId(const std::string&) {}
void BroadcastFeedbackEvent(char, int, int) { Check(false, "diagnostics must not emit feedback"); }
}

namespace {
void StartCases()
{
	kiki_runtime_start_diagnostics_t s {};
	s.status = KIKI_START_DIAGNOSTICS_VALID;
	s.profile_verified = 1;
	s.valid_fields = KIKI_START_DIAGNOSTIC_BALL_DEVICES;
	s.device_capacity = KIKI_START_DIAGNOSTIC_DEVICE_CAPACITY;
	s.device_count = 2;
	s.failed_device_index = UINT32_MAX;
	s.devices[0].device_index = 5;
	s.devices[0].ball_count = 3;
	s.devices[0].device_state_word = 0x80120011u;
	s.devices[1].device_index = 9;
	s.devices[1].device_state_word = UINT32_MAX;
	auto rows = Kiki::StartDiagnosticsToArray(KIKI_STATUS_OK, s);
	Check(rows.size() == 3 && rows[0].size() == 10 && rows[0][5] == 2, "device-only snapshot retains two rows");
	Check(rows[0][4] == 8 && rows[0][7] == -1, "device-only validity does not invent reconciled accounting");
	Check(rows[1][0] == 5 && rows[2][0] == 9, "device identity survives sparse indices");
	Check(rows[1][1] == 3 && rows[1][2] == 1 && rows[1][3] == 17 &&
		rows[1][4] == 18 && rows[1][5] == 128, "high state byte does not overflow script signed integers");
	Check(rows[2][2] == 0 && rows[2][3] == -1 && rows[2][5] == -1, "unknown state word is not healthy zero");
	Check(Kiki::StartDiagnosticsToArray(KIKI_STATUS_IO_ERROR, s).size() == 1, "failed API cannot expose stale healthy data");
	s.status = KIKI_START_DIAGNOSTICS_UNREADABLE_MEMORY;
	Check(Kiki::StartDiagnosticsToArray(KIKI_STATUS_OK, s).size() == 1, "unreadable snapshot cannot expose devices");
	s.status = KIKI_START_DIAGNOSTICS_VALID;
	s.profile_verified = 0;
	Check(Kiki::StartDiagnosticsToArray(KIKI_STATUS_OK, s).size() == 1, "unverified profile cannot expose devices");
	s.profile_verified = 1;
	s.device_count = KIKI_START_DIAGNOSTIC_DEVICE_CAPACITY + 1;
	rows = Kiki::StartDiagnosticsToArray(KIKI_STATUS_OK, s);
	Check(rows.size() == 1 && rows[0][1] == KIKI_STATUS_INTERNAL_ERROR, "invalid ABI cardinality fails closed");
}

void ProbeCases()
{
	kiki_runtime_profile_probe_diagnostics_t s {};
	s.status = KIKI_PROFILE_PROBES_VALID;
	s.profile_verified = 1;
	s.probe_capacity = KIKI_PROFILE_PROBE_CAPACITY;
	s.probe_count = s.valid_probe_count = 1;
	auto& p = s.probes[0];
	p.probe_index = 7;
	p.status = KIKI_PROFILE_PROBE_VALID;
	p.width = 1;
	p.value = p.raw_value = 1;
	std::strcpy(p.tag_utf8, "ball_devices_ready");
	auto values = Kiki::ProfileProbeToArray(KIKI_STATUS_OK, s, "ball_devices_ready");
	Check(values.size() == 12 && values[4] == 1 && values[5] == 1 && values[6] == 1 &&
		values[7] == 1 && values[9] == 7, "exact tag resolves the runtime-owned probe");
	for (const auto& tag : { "", "ball_devices", "ball_devices_ready_more", "BALL_DEVICES_READY" }) {
		values = Kiki::ProfileProbeToArray(KIKI_STATUS_OK, s, tag);
		Check(values[4] == 0 && values[7] == -1 && values[9] == -1, "missing tag cannot appear as a ready or unready probe");
	}
	values = Kiki::ProfileProbeToArray(KIKI_STATUS_IO_ERROR, s, "ball_devices_ready");
	Check(values[1] == KIKI_STATUS_IO_ERROR && values[4] == 0 && values[7] == -1, "API failure cannot expose stale probe success");
	s.status = KIKI_PROFILE_PROBES_PARTIAL;
	s.valid_probe_count = 0;
	p.status = KIKI_PROFILE_PROBE_UNREADABLE_MEMORY;
	values = Kiki::ProfileProbeToArray(KIKI_STATUS_OK, s, "ball_devices_ready");
	Check(values[2] == 2 && values[4] == 1 && values[5] == 2 && values[7] == -1, "partial evidence keeps entry-local failure explicit");
	p.status = KIKI_PROFILE_PROBE_VALID;
	p.value = UINT32_MAX;
	values = Kiki::ProfileProbeToArray(KIKI_STATUS_OK, s, "ball_devices_ready");
	Check(values[5] == 1 && values[7] == -1, "32-bit probe patterns retain their signed representation with separate validity");
	s.probe_count = KIKI_PROFILE_PROBE_CAPACITY + 1;
	Check(Kiki::ProfileProbeToArray(KIKI_STATUS_OK, s, "ball_devices_ready")[1] == KIKI_STATUS_INTERNAL_ERROR,
		"oversized probe cardinality fails closed");
}

void QueueCases()
{
	kiki_runtime_event_queue_diagnostics_t s {};
	s.status = KIKI_EVENT_QUEUE_VALID;
	s.profile_verified = 1;
	s.entry_capacity = KIKI_EVENT_QUEUE_ENTRY_CAPACITY;
	s.tail_matches_walk = 1;
	s.walk_status = KIKI_EVENT_QUEUE_WALK_EMPTY;
	auto rows = Kiki::EventQueueDiagnosticsToArray(KIKI_STATUS_OK, s);
	Check(rows.size() == 1 && rows[0].size() == 12 && rows[0][9] == 1, "verified empty scheduler is complete");
	s.current_address = 0x100;
	Check(Kiki::EventQueueDiagnosticsToArray(KIKI_STATUS_OK, s)[0][9] == 0,
		"empty head with an unobserved current task is inconclusive");
	s.head_address = s.tail_address = 0x100;
	s.entry_count = 1;
	s.walk_status = KIKI_EVENT_QUEUE_WALK_TERMINATED;
	s.current_in_queue = 1;
	s.entries[0].entry_address = 0x100;
	s.entries[0].event_id = 0x3a;
	s.entries[0].flags = 0x200;
	s.entries[0].remaining_ticks = -2;
	s.entries[0].is_current = 1;
	rows = Kiki::EventQueueDiagnosticsToArray(KIKI_STATUS_OK, s);
	Check(rows[0][5] == 1 && rows[0][6] == 1 && rows[0][9] == 1 && rows[1][0] == 0x3a &&
		rows[1][2] == -2 && rows[1][3] == 1, "current task is included in an otherwise complete queue");
	for (const uint32_t walk : { KIKI_EVENT_QUEUE_WALK_TRUNCATED, KIKI_EVENT_QUEUE_WALK_CYCLE }) {
		s.walk_status = walk;
		rows = Kiki::EventQueueDiagnosticsToArray(KIKI_STATUS_OK, s);
		Check(rows.size() == 2 && rows[0][9] == 0, "partial traversal preserves evidence but never claims task absence");
	}
	s.walk_status = KIKI_EVENT_QUEUE_WALK_TERMINATED;
	s.tail_matches_walk = 0;
	Check(Kiki::EventQueueDiagnosticsToArray(KIKI_STATUS_OK, s)[0][9] == 0, "tail mismatch is incomplete");
	s.tail_matches_walk = 1;
	s.current_in_queue = 0;
	Check(Kiki::EventQueueDiagnosticsToArray(KIKI_STATUS_OK, s)[0][9] == 0, "current task outside traversal is incomplete");
	s.status = KIKI_EVENT_QUEUE_UNREADABLE_MEMORY;
	rows = Kiki::EventQueueDiagnosticsToArray(KIKI_STATUS_OK, s);
	Check(rows.size() == 1 && rows[0][9] == 0, "unreadable memory cannot look like an empty complete queue");
	s.status = KIKI_EVENT_QUEUE_VALID;
	s.entry_count = KIKI_EVENT_QUEUE_ENTRY_CAPACITY + 1;
	rows = Kiki::EventQueueDiagnosticsToArray(KIKI_STATUS_OK, s);
	Check(rows.size() == 1 && rows[0][1] == KIKI_STATUS_INTERNAL_ERROR && !rows[0][9], "oversized queue fails closed");
}

void ScriptBoundary()
{
	ScriptablePluginAPI api {};
	api.version = 1;
	api.RegisterScriptClass = [](ScriptClassDef* def) { controllerClass = def; def->name.id = 1; };
	api.RegisterScriptArrayType = [](ScriptArrayDef* def) { arrayTypes[def->name.name] = def; };
	api.UnregisterScriptClass = [](ScriptClassDef*) {};
	api.UnregisterScriptArrayType = [](ScriptArrayDef*) {};
	api.SubmitTypeLibrary = [](unsigned int) {};
	api.SetCOMObjectOverride = [](const char*, const ScriptClassDef*) {};
	Kiki::RegisterControllerScriptClass(&api, 1);
	Check(controllerClass != nullptr, "controller registered");
	void* instance = controllerClass->CreateObject();
	for (const auto& name : { "GetStartDiagnostics", "GetProfileProbe", "GetEventQueueDiagnostics" }) {
		ScriptClassMemberDef* member = nullptr;
		for (unsigned int i = 0; i < controllerClass->nMembers; ++i)
			if (std::strcmp(controllerClass->members[i].name.name, name) == 0)
				member = &controllerClass->members[i];
		Check(member != nullptr, "diagnostic method registered with its public name");
		const bool probe = std::strcmp(name, "GetProfileProbe") == 0;
		Check(member->nArgs == (probe ? 1u : 0u), "diagnostic arity matches table API");
		if (probe)
			Check(std::strcmp(member->callArgType[0].name, "string") == 0, "probe selection is a tag string");
		auto* type = arrayTypes.at(member->type.name);
		Check(type->nDimensions == (probe ? 1u : 2u) && std::strcmp(type->type.name, "int32") == 0,
			"script return type is the declared integer array shape");
		char tag[] = "ball_devices_ready";
		ScriptVariant arg {}, result {};
		arg.vString.string = tag;
		member->Call(instance, 0, probe ? &arg : nullptr, &result);
		auto* array = result.vArray;
		Check(array && array->lengths[0] == (probe ? 12u : 1u), "stopped calls return explicit metadata");
		if (!probe)
			Check(array->lengths[1] == (std::strcmp(name, "GetStartDiagnostics") == 0 ? 10u : 12u),
				"script matrix width matches schema");
		const auto* data = reinterpret_cast<const int32_t*>(&array->lengths[type->nDimensions]);
		Check(data[0] == 1 && data[1] == KIKI_STATUS_INVALID_STATE && data[2] == 0,
			"stopped runtime cannot be confused with valid empty data through script marshalling");
		array->Release(array);
	}
	int positionProperties = 0;
	for (unsigned int index = 0; index < controllerClass->nMembers; ++index) {
		auto& member = controllerClass->members[index];
		const bool isX = std::strcmp(member.name.name, "SecondScreenXPercent") == 0;
		if (!isX && std::strcmp(member.name.name, "SecondScreenYPercent") != 0) continue;
		Check(member.nArgs == 0, "preview positions are read-only to table scripts");
		for (int value : {0, 100, 50, 1, 58}) {
			(isX ? Kiki::testSecondScreenX : Kiki::testSecondScreenY) = value;
			ScriptVariant result {};
			member.Call(instance, 0, nullptr, &result);
			Check(result.vInt == value, "position getter observes live edits without restart");
		}
		++positionProperties;
	}
	Check(positionProperties == 2, "both preview position properties registered");
	bool sizeRead = false, previewConfigured = false, projectionConfigured = false;
	for (unsigned int index = 0; index < controllerClass->nMembers; ++index) {
		auto& member = controllerClass->members[index];
		if (std::strcmp(member.name.name, "SecondScreenSizeIndex") == 0) {
			Check(member.nArgs == 0, "size is read-only to table scripts");
			for (int value : {0, 1, 2, 1}) {
				Kiki::testSecondScreenSize = value;
				ScriptVariant result {};
				member.Call(instance, 0, nullptr, &result);
				Check(result.vInt == value, "size follows live setting");
			}
			sizeRead = true;
		}
		if (std::strcmp(member.name.name, "ConfigureSecondScreen") == 0) {
			Check(member.nArgs == 1, "preview capability accepts one boolean");
			for (bool value : {true, false, true}) {
				ScriptVariant arg {}, result {};
				arg.vBool = value;
				member.Call(instance, 0, &arg, &result);
				Check(Kiki::testSecondScreenAvailable == value, "authored preview capability reaches UI");
			}
			previewConfigured = true;
		}
		if (std::strcmp(member.name.name, "ConfigureDisplayRegions") == 0) {
			std::string definition = R"({"version":1,"source":3,"size":[848,480],"regions":[{"id":100,"rect":[0,0,32,32]}]})";
			for (bool enabled : {true, false}) {
				ScriptVariant arg {}, result {};
				arg.vString.string = enabled ? definition.data() : const_cast<char*>("");
				member.Call(instance, 0, &arg, &result);
				Check(Kiki::testProjectionAvailable == enabled, "valid projection configuration controls UI capability");
			}
			projectionConfigured = true;
		}
	}
	Check(sizeRead && previewConfigured && projectionConfigured, "new presentation script members are registered");
	bool secondScreenRead = false;
	for (unsigned int index = 0; index < controllerClass->nMembers; ++index) {
		auto& member = controllerClass->members[index];
		if (std::strcmp(member.name.name, "SecondScreenPreviewEnabled") != 0) continue;
		Check(member.nArgs == 0, "second-screen preference is read-only to table scripts");
		for (bool enabled : {false, true, false, true}) {
			Kiki::testSecondScreenPreview = enabled;
			ScriptVariant result {};
			member.Call(instance, 0, nullptr, &result);
			Check(result.vBool == enabled, "second-screen visibility observes live toggle changes");
		}
		secondScreenRead = true;
	}
	Check(secondScreenRead, "second-screen visibility getter registered");
	bool brightnessRead = false;
	for (unsigned int index = 0; index < controllerClass->nMembers; ++index) {
		auto& member = controllerClass->members[index];
		if (std::strcmp(member.name.name, "ProjectionBrightness") != 0) continue;
		Check(member.nArgs == 0, "projection brightness is read-only to table scripts");
		for (int value : {100, 0, 200, 500, 100}) {
			Kiki::testProjectionBrightness = value;
			ScriptVariant result {};
			member.Call(instance, 0, nullptr, &result);
			Check(result.vInt == value, "script getter observes live brightness edits without restart");
		}
		brightnessRead = true;
	}
	Check(brightnessRead, "projection brightness getter registered");
	bool previewGet = false, previewSet = false;
	for (unsigned int index = 0; index < controllerClass->nMembers; ++index) {
		auto& member = controllerClass->members[index];
		if (std::strcmp(member.name.name, "TopperPreviewState") != 0) continue;
		ScriptVariant value {}, result {};
		value.vInt = 2;
		if (member.nArgs == 1) {
			member.Call(instance, 0, &value, &result);
			Check(Kiki::testPreview == 2, "preview setter reaches presentation state");
			previewSet = true;
		} else {
			Kiki::testPreview = 1;
			member.Call(instance, 0, nullptr, &result);
			Check(result.vInt == 1, "preview getter marshals integer");
			previewGet = true;
		}
	}
	Check(previewGet && previewSet, "preview read/write property registered");
	bool regionsCalled = false;
	for (unsigned int index = 0; index < controllerClass->nMembers; ++index) {
		auto& member = controllerClass->members[index];
		if (std::strcmp(member.name.name, "ConfigureDisplayRegions") != 0) continue;
		Check(member.nArgs == 1 && std::strcmp(member.callArgType[0].name, "string") == 0,
			"region configuration accepts one table-authored JSON string");
		char definition[] = R"({"version":1,"source":3,"size":[8,6],"regions":[{"id":100,"rect":[0,0,4,3]}]})";
		ScriptVariant argument {}, result {};
		argument.vString.string = definition;
		member.Call(instance, 0, &argument, &result);
		char empty[] = "";
		argument.vString.string = empty;
		member.Call(instance, 0, &argument, &result);
		regionsCalled = true;
	}
	Check(regionsCalled, "region configuration is callable through the Controller script boundary");
	PSC_RELEASE(controllerClass, instance);
	Kiki::UnregisterControllerScriptClass(&api);
}
}

int main()
{
	StartCases();
	ProbeCases();
	QueueCases();
	ScriptBoundary();
	std::puts("Read-only diagnostic evidence, failure states, and Controller marshalling passed");
	return 0;
}
