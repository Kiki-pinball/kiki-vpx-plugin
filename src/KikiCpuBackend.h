#pragma once
#include <kiki/kiki_runtime.h>
#include <cstring>
#include <cctype>
#include <string>
#include <string_view>

namespace Kiki {
inline constexpr uint32_t kAdditionalPlatform = 0;
inline constexpr std::string_view kTrialBackend{};
inline constexpr char kCpuBackendHelp[] =
   "Leave empty for automatic SPIKE 2 CPU selection and normal saves. The supported backend is dynarmic.";
}

namespace Kiki {
inline bool AdditionalPlatform(uint32_t platform)
{
	return kAdditionalPlatform != 0 && platform == kAdditionalPlatform;
}

// Automatic selection always uses the normal session and saved data.
inline bool ExperimentalCpuBackend(std::string_view requested)
{
	return !kTrialBackend.empty() && requested == kTrialBackend;
}

inline bool PlatformCpuBackend(std::string_view name)
{
	return name == "dynarmic" || ExperimentalCpuBackend(name);
}

inline bool ValidateCpuBackend(std::string_view requested, std::string* error)
{
	if (requested.empty() || PlatformCpuBackend(requested))
		return true;
	if (error) {
		*error = requested == "unicorn" ? "Unicorn has been removed. " : "Unknown CPU backend. ";
		*error += "Clear CpuBackend in [Plugin.Kiki] to use the SPIKE platform default.";
	}
	return false;
}

inline bool CpuMatchesPlatform(std::string_view name, uint32_t platform)
{
	if (platform == KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF)
		return name == "dynarmic";
	if (AdditionalPlatform(platform))
		return ExperimentalCpuBackend(name);
	return false;
}

// The pinned runtime ORs these options into the host flags at creation.
// Match its two IC names and last valid assignment. Refuse a conflicting
// trial before touching state, without changing the process environment.
inline bool TrialConflictsWithOptions(std::string_view cpu, const char* options)
{
	if (!ExperimentalCpuBackend(cpu) || !options) return false;
	bool online = false;
	auto separator = [](unsigned char c) { return c == ',' || c == ';' || std::isspace(c); };
	while (*options) {
		while (*options && separator(*options)) ++options;
		const char* start = options;
		while (*options && !separator(*options)) ++options;
		const std::string_view token(start, size_t(options - start));
		const auto equals = token.find('=');
		const auto name = token.substr(0, equals);
		if (name != "KIKI_RUNTIME_FLAG_IC_ONLINE" && name != "KIKI_RUNTIME_FLAG_SPIKE2_IC_ONLINE")
			continue;
		const auto value = equals == token.npos ? std::string_view{} : token.substr(equals + 1);
		if (value.empty() || value == "1" || value == "on" || value == "true" || value == "yes")
			online = true;
		else if (value == "0" || value == "off" || value == "false" || value == "no")
			online = false;
	}
	return online;
}

/* The runtime entry points used here, passed in so the policy is testable
 * without a runtime library. */
struct CpuBackendApi {
	int32_t (KIKI_CALL* select)(kiki_runtime_t*, const char*);
	int32_t (KIKI_CALL* query)(const kiki_runtime_t*, kiki_runtime_cpu_backend_info_t*);
	const char* (KIKI_CALL* statusText)(int32_t);
	std::string_view providerCpu{};
};

/* The runtime's own report, read back after selection and again after load:
 * a runtime must confirm the requested CPU rather than run another one. */
inline bool VerifyCpuBackend(const CpuBackendApi& api, const kiki_runtime_t* runtime,
	std::string_view requested, bool loaded, kiki_runtime_cpu_backend_info_t* reported,
	std::string* error)
{
	const auto fail = [&](const std::string& reason) {
		if (error)
			*error = "CpuBackend '" + std::string(requested) + "': " + reason +
				"; no other CPU was started";
		return false;
	};
	kiki_runtime_cpu_backend_info_t info;
	memset(&info, 0, sizeof(info));
	info.struct_size = sizeof(info);
	const int32_t status = api.query(runtime, &info);
	if (status != KIKI_STATUS_OK)
		return fail(std::string("the runtime could not report its CPU (") +
			api.statusText(status) + ")");
	if (info.info_version != KIKI_RUNTIME_CPU_BACKEND_INFO_VERSION ||
	    !memchr(info.selected_name_utf8, 0, sizeof(info.selected_name_utf8)) ||
	    !memchr(info.active_name_utf8, 0, sizeof(info.active_name_utf8)))
		return fail("the runtime returned an incompatible CPU report");
	const std::string_view selected(info.selected_name_utf8);
	if ((api.providerCpu.empty() ? !PlatformCpuBackend(selected) : selected != api.providerCpu) || (!requested.empty() && requested != selected) ||
	    (loaded ? selected != info.active_name_utf8 : info.active_name_utf8[0] != 0))
		return fail(std::string("the runtime reported selected '") + info.selected_name_utf8 +
			"' and active '" + info.active_name_utf8 + "'");
	// The ABI flag describes instruction coverage, independently of session policy.
	if (info.experimental != 1u || info.native_diagnostics_available != 0)
		return fail("the runtime CPU capabilities do not match this plugin");
	if (reported)
		*reported = info;
	return true;
}

/* Called after create and before the first load: the first load attempt
 * freezes the selection for this runtime instance, restarts included. */
inline bool SelectCpuBackend(const CpuBackendApi& api, kiki_runtime_t* runtime,
	std::string_view requested, std::string* error, kiki_runtime_cpu_backend_info_t* reported = nullptr)
{
	if (!ValidateCpuBackend(requested, error))
		return false;
	if (requested.empty())
		return VerifyCpuBackend(api, runtime, requested, false, reported, error);
	const std::string name(requested);
	const int32_t status = api.select(runtime, name.c_str());
	if (status != KIKI_STATUS_OK) {
		if (error)
			*error = "CpuBackend '" + name + "' was rejected by the runtime (" +
				api.statusText(status) + "); this runtime may not include that CPU, "
				"and no other CPU was started";
		return false;
	}
	return VerifyCpuBackend(api, runtime, requested, false, reported, error);
}
}
