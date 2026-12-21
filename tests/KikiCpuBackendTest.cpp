// license:GPLv3+
#include "KikiCpuBackend.h"

#include <cassert>
#include <cstring>
#include <string>

namespace {
// What the fake runtime does with a selection and then reports.
int32_t selectStatus = KIKI_STATUS_OK;
int32_t queryStatus = KIKI_STATUS_OK;
uint32_t reportVersion = KIKI_RUNTIME_CPU_BACKEND_INFO_VERSION;
std::string selected, active, lastSelect;
bool terminated = true, wrongCapabilities = false;
int selectCalls = 0;

int32_t KIKI_CALL Select(kiki_runtime_t*, const char* name)
{
	++selectCalls;
	lastSelect = name;
	if (selectStatus == KIKI_STATUS_OK)
		selected = name;
	return selectStatus;
}
int32_t KIKI_CALL Query(const kiki_runtime_t*, kiki_runtime_cpu_backend_info_t* info)
{
	if (queryStatus != KIKI_STATUS_OK)
		return queryStatus;
	info->info_version = reportVersion;
	info->experimental = (selected == "dynarmic" || selected == "dynarmic-a64") != wrongCapabilities;
	info->native_diagnostics_available = selected == "unicorn";
	std::strncpy(info->selected_name_utf8, selected.c_str(), sizeof(info->selected_name_utf8));
	std::strncpy(info->active_name_utf8, active.c_str(), sizeof(info->active_name_utf8));
	if (!terminated)
		std::memset(info->active_name_utf8, 'x', sizeof(info->active_name_utf8));
	return KIKI_STATUS_OK;
}
const char* KIKI_CALL Text(int32_t status)
{
	return status == KIKI_STATUS_NOT_IMPLEMENTED ? "NOT_IMPLEMENTED" : "OTHER";
}
const Kiki::CpuBackendApi api { Select, Query, Text };
kiki_runtime_t* const runtime = nullptr;

void Reset()
{
	selectStatus = queryStatus = KIKI_STATUS_OK;
	reportVersion = KIKI_RUNTIME_CPU_BACKEND_INFO_VERSION;
	selected = "dynarmic";
	wrongCapabilities = false;
	active.clear();
	lastSelect.clear();
	terminated = true;
	selectCalls = 0;
}
bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
}

int main()
{
	using namespace Kiki;
	// Automatic selection retains the same save and online policy.
	assert(!ExperimentalCpuBackend(""));
	assert(!ExperimentalCpuBackend("dynarmic"));
	assert(!PlatformCpuBackend(""));
	assert(!AdditionalPlatform(0));
	std::string error;
	assert(!ValidateCpuBackend("Unicorn", &error));
	assert(!ValidateCpuBackend("unicorn", &error) && Has(error, "Clear CpuBackend"));
	assert(!ValidateCpuBackend("auto", &error));
	assert(CpuMatchesPlatform("dynarmic", KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF));
	assert(!CpuMatchesPlatform("dynarmic", UINT32_MAX));
	assert(!CpuMatchesPlatform("dynarmic-a64", KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF));
	assert(!CpuMatchesPlatform("dynarmic", UINT32_MAX));
	const char* online = "KIKI_RUNTIME_FLAG_IC_ONLINE=1";
	assert(!TrialConflictsWithOptions("", online));
	assert(!TrialConflictsWithOptions("dynarmic", online));
	assert(!Has(kCpuBackendHelp, "dynarmic-a64"));
	assert(!ExperimentalCpuBackend("dynarmic-a64"));
	assert(!CpuMatchesPlatform("dynarmic-a64", UINT32_MAX));
	Reset();
	assert(!SelectCpuBackend(api, runtime, "dynarmic-a64", &error) && selectCalls == 0);
	assert(Has(error, "Clear CpuBackend"));
	selected = "dynarmic-a64";
	assert(!SelectCpuBackend(api, runtime, "", &error) && selectCalls == 0);
	active = selected;
	assert(!VerifyCpuBackend(api, runtime, selected, true, nullptr, &error));
	const char* available[] = {"dynarmic"};
	for (const char* name : available) {
		Reset();
		selected = name;
		kiki_runtime_cpu_backend_info_t before{};
		assert(SelectCpuBackend(api, runtime, "", &error, &before) && selectCalls == 0);
		assert(selected == before.selected_name_utf8);
		active = name;
		assert(VerifyCpuBackend(api, runtime, before.selected_name_utf8, true, nullptr, &error));
		wrongCapabilities = true;
		assert(!VerifyCpuBackend(api, runtime, name, true, nullptr, &error));
	}
	for (const char* unsupported : {"", "unicorn"}) {
		Reset();
		selected = unsupported;
		assert(!SelectCpuBackend(api, runtime, "", &error) && selectCalls == 0);
	}
	Reset();
	active = selected;
	assert(!SelectCpuBackend(api, runtime, "", &error));

	// A normal Dynarmic CPU is confirmed before load and again once active.
	Reset();
	assert(SelectCpuBackend(api, runtime, "dynarmic", &error));
	assert(selectCalls == 1 && lastSelect == "dynarmic");
	active = "dynarmic";
	kiki_runtime_cpu_backend_info_t info {};
	assert(VerifyCpuBackend(api, runtime, "dynarmic", true, &info, &error));
	assert(std::strcmp(info.active_name_utf8, "dynarmic") == 0 && info.experimental == 1);
	Reset();
	assert(!SelectCpuBackend(api, runtime, "unicorn", &error) && selectCalls == 0);
	assert(Has(error, "removed") && Has(error, "Clear CpuBackend"));

	// A runtime without the CPU rejects it, and nothing else is started.
	Reset();
	selectStatus = KIKI_STATUS_NOT_IMPLEMENTED;
	error.clear();
	assert(!SelectCpuBackend(api, runtime, "dynarmic", &error));
	assert(Has(error, "'dynarmic'") && Has(error, "NOT_IMPLEMENTED") &&
		Has(error, "may not include") && Has(error, "no other CPU was started"));

	// A runtime that keeps another selection is refused.
	Reset();
	selected = "unicorn";
	error.clear();
	assert(!VerifyCpuBackend(api, runtime, "dynarmic", false, nullptr, &error));
	assert(Has(error, "selected 'unicorn'"));

	// After load the active CPU must be the requested one.
	Reset();
	assert(SelectCpuBackend(api, runtime, "dynarmic", &error));
	active = "unicorn";
	error.clear();
	assert(!VerifyCpuBackend(api, runtime, "dynarmic", true, nullptr, &error));
	assert(Has(error, "active 'unicorn'") && Has(error, "no other CPU was started"));
	active.clear();
	assert(!VerifyCpuBackend(api, runtime, "dynarmic", true, nullptr, &error));

	// Unreadable or incompatible reports never count as confirmation.
	Reset();
	selected = "dynarmic";
	queryStatus = KIKI_STATUS_INTERNAL_ERROR;
	assert(!VerifyCpuBackend(api, runtime, "dynarmic", false, nullptr, &error));
	assert(Has(error, "could not report"));
	Reset();
	selected = "dynarmic";
	reportVersion = 2;
	assert(!VerifyCpuBackend(api, runtime, "dynarmic", false, nullptr, &error));
	Reset();
	selected = "dynarmic";
	terminated = false;
	assert(!VerifyCpuBackend(api, runtime, "dynarmic", false, nullptr, &error));
	assert(Has(error, "incompatible"));
}
