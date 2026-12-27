// license:GPLv3+
#pragma once
#include <cstdlib>
#include <cerrno>
#include <filesystem>
#include <memory>
#include <string>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <curl/curl.h>

namespace kiki::ic_cabinet {
inline std::string cabinetKey(bool members) {
    namespace fs = std::filesystem;
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    fs::path base;
    if (xdg && fs::path(xdg).is_absolute()) base = xdg;
    else if (home && fs::path(home).is_absolute()) base = fs::path(home) / ".config";
    else return {};
    const auto folder = base / (members ? "kiki-private" : "kiki") / "ic";
    fs::create_directories(folder);
    const auto file = folder / "cabinet.key";
    constexpr int flags = O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;
    int fd = open(file.c_str(), O_RDONLY | flags);
    char key[32]{};
    if (fd >= 0) {
        struct stat state{};
        const bool ok = fstat(fd, &state) == 0 && S_ISREG(state.st_mode) &&
            state.st_uid == geteuid() && !(state.st_mode & 077) && state.st_size == sizeof key &&
            read(fd, key, sizeof key) == sizeof key;
        close(fd);
        if (!ok) return {};
    } else {
        if (errno != ENOENT) return {};
        fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd < 0) return {};
        const bool random = read(fd, key, sizeof key) == sizeof key;
        close(fd);
        if (!random) return {};
        fd = open(file.c_str(), O_CREAT | O_EXCL | O_WRONLY | flags, 0600);
        if (fd < 0) return {};
        const bool saved = write(fd, key, sizeof key) == sizeof key;
        if (close(fd) || !saved) return {};
    }
    return {key, sizeof key};
}

inline std::string fetchCode(const std::string& token) {
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> request(curl_easy_init(), curl_easy_cleanup);
    const auto auth = "Authorization: Bearer " + token;
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(
        curl_slist_append(nullptr, auth.c_str()), curl_slist_free_all);
    auto* handle = request.get();
    std::string body;
    auto receive = +[](char* data, size_t size, size_t count, void* context) -> size_t {
        auto& text = *static_cast<std::string*>(context);
        if (size != 1 || count > 24 - text.size()) return 0;
        text.append(data, count);
        return count;
    };
    long status = 0;
    if (!handle || !headers ||
        curl_easy_setopt(handle, CURLOPT_URL, "https://ic.kiki-pinball.com/api/cabinet/code") ||
        curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L) ||
        curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, 8000L) ||
        curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers.get()) ||
        curl_easy_setopt(handle, CURLOPT_POSTFIELDS, "") ||
        curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, receive) ||
        curl_easy_setopt(handle, CURLOPT_WRITEDATA, &body) ||
        curl_easy_perform(handle) || curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status) ||
        status != 200) return {};
    return body;
}
} // namespace kiki::ic_cabinet
