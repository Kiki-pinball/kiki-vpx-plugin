// Cabinet protocol v1. Keep the Windows implementation identical in Gadget and VPX.
// Only an explicit Pair cabinet action touches this key or contacts the IC site.
#pragma once
#include <filesystem>
#include <string>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>
#include <winhttp.h>
#else
#include "KikiIcPosix.h"
#endif

namespace kiki::ic_cabinet {
#ifdef _WIN32
inline std::string cabinetKey(bool members) {
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw))) return {};
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> root(raw, CoTaskMemFree);
    const auto folder = std::filesystem::path(raw) / (members ? L"Kiki Private" : L"Kiki") / L"IC";
    std::filesystem::create_directories(folder);
    const auto file = folder / L"cabinet.key";
    // CREATE_NEW plus exclusive sharing prevents a simultaneous first request
    // in the other application from creating a second identity.
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    unsigned char key[32]{};
    DWORD size = 0;
    if (handle != INVALID_HANDLE_VALUE) {
        const bool ok = GetFileSize(handle, nullptr) == sizeof key &&
            ReadFile(handle, key, sizeof key, &size, nullptr) && size == sizeof key;
        CloseHandle(handle);
        if (!ok) return {};
    } else {
        if (GetLastError() != ERROR_FILE_NOT_FOUND ||
            BCryptGenRandom(nullptr, key, sizeof key, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
        handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) return {};
        const bool ok = WriteFile(handle, key, sizeof key, &size, nullptr) && size == sizeof key;
        CloseHandle(handle);
        if (!ok) return {};
    }
    return {reinterpret_cast<const char*>(key), sizeof key};
}

inline std::string fetchCode(const std::string& token) {
    using Handle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Handle session(WinHttpOpen(L"Kiki IC/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        nullptr, nullptr, 0), WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(), 3000, 3000, 4000, 4000)) return {};
    Handle host(WinHttpConnect(session.get(), L"ic.kiki-pinball.com", INTERNET_DEFAULT_HTTPS_PORT, 0),
                WinHttpCloseHandle);
    if (!host) return {};
    Handle request(WinHttpOpenRequest(host.get(), L"POST", L"/api/cabinet/code", nullptr, nullptr,
                                      nullptr, WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
    DWORD off = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES;
    const auto header = L"Authorization: Bearer " + std::wstring(token.begin(), token.end());
    DWORD status = 0, size = sizeof status;
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) ||
        !WinHttpSendRequest(request.get(), header.c_str(), DWORD(-1), nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr) ||
        !WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &status, &size, nullptr) || status != 200) return {};
    std::string body;
    while (body.size() <= 24) {
        char bytes[25];
        DWORD count = 0;
        if (!WinHttpReadData(request.get(), bytes, sizeof bytes, &count)) return {};
        if (!count) return body;
        body.append(bytes, count);
    }
    return {};
}
#endif

inline std::string pairingMessage(const std::string& body) {
    if (body.size() < 10 || body.size() > 19 || body[8] != ':' ||
        body.find_first_not_of("ABCDEFGHJKLMNPQRSTUVWXYZ23456789") != 8 ||
        body.find_first_not_of("0123456789", 9) != std::string::npos)
        return "Pairing unavailable. Try again later.";
    return "ic.kiki-pinball.com > My cabinets: " + body.substr(0,4) + "-" + body.substr(4,4) +
           "  |  Linked profiles: " + body.substr(9);
}

inline std::string requestCode(bool members) {
    const auto key = cabinetKey(members);
    if (key.size() != 32) return "Cannot access this cabinet's key. Try again.";
    constexpr char hex[] = "0123456789abcdef";
    std::string token;
    for (unsigned char byte : key) {
        token += hex[byte >> 4];
        token += hex[byte & 15];
    }
    return pairingMessage(fetchCode(token));
}
} // namespace kiki::ic_cabinet
