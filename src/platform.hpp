#pragma once

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif

namespace brie {
inline std::string utf8_path(const std::filesystem::path& path) { return path.u8string(); }
inline std::filesystem::path file_path(const std::string& path) { return std::filesystem::u8path(path); }

#ifdef _WIN32
inline std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const auto length = static_cast<int>(text.size());
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length,
                                   nullptr, 0, nullptr, nullptr);
    if (!size) throw std::runtime_error("Invalid UTF-16 text");
    std::string result(static_cast<size_t>(size), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length,
                             result.data(), size, nullptr, nullptr))
        throw std::runtime_error("Cannot convert UTF-16 text");
    return result;
}

inline std::filesystem::path windows_env(const wchar_t* name) {
    DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    DWORD length = GetEnvironmentVariableW(name, value.data(), size);
    if (!length || length >= size) return {};
    value.resize(length);
    return value;
}

inline std::filesystem::path home_directory() { return windows_env(L"USERPROFILE"); }
#else
inline std::filesystem::path home_directory() {
    const char* home = std::getenv("HOME");
    return home ? std::filesystem::path(home) : std::filesystem::path();
}
#endif

inline std::filesystem::path temporary_name(const std::filesystem::path& base) {
    static std::atomic<unsigned long> serial{0};
    auto name = base;
    name += ".brie-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
          + "-" + std::to_string(serial++);
    return name;
}

// Files are created exclusively in the destination directory so replacement
// stays on the same volume and cancellation leaves the previous file intact.
class AtomicFile {
    std::filesystem::path temporary_;
    int fd_ = -1;
public:
    explicit AtomicFile(const std::filesystem::path& target) {
#ifdef _WIN32
        for (int attempt = 0; attempt < 32; ++attempt) {
            temporary_ = temporary_name(target);
            fd_ = _wopen(temporary_.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT,
                         _S_IREAD | _S_IWRITE);
            if (fd_ >= 0 || errno != EEXIST) break;
        }
#else
        auto pattern = target.string() + ".brie-XXXXXX";
        fd_ = mkstemp(pattern.data());
        if (fd_ >= 0) temporary_ = pattern;
#endif
        if (fd_ < 0) throw std::runtime_error("Cannot create temporary file for " + utf8_path(target));
    }
    AtomicFile(const AtomicFile&) = delete;
    AtomicFile& operator=(const AtomicFile&) = delete;
    ~AtomicFile() {
        if (fd_ >= 0) {
#ifdef _WIN32
            _close(fd_);
#else
            close(fd_);
#endif
        }
        if (!temporary_.empty()) {
            std::error_code ignored;
            std::filesystem::remove(temporary_, ignored);
        }
    }
    void preserve_permissions(const std::filesystem::path& target) {
#ifndef _WIN32
        struct stat st{};
        if (stat(target.c_str(), &st) == 0) {
            if (fchmod(fd_, st.st_mode & 0777) < 0) throw std::runtime_error("Cannot preserve permissions");
        } else {
            mode_t mask = umask(0); umask(mask);
            if (fchmod(fd_, 0666 & ~mask) < 0) throw std::runtime_error("Cannot set permissions");
        }
#else
        (void)target; // ReplaceFileW preserves the destination's ACL.
#endif
    }
    void write(std::string_view bytes) {
        while (!bytes.empty()) {
#ifdef _WIN32
            auto n = _write(fd_, bytes.data(), static_cast<unsigned>(bytes.size()));
#else
            auto n = ::write(fd_, bytes.data(), bytes.size());
#endif
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) throw std::runtime_error("Write failed");
            bytes.remove_prefix(static_cast<size_t>(n));
        }
    }
    void replace(const std::filesystem::path& target) {
#ifdef _WIN32
        if (_commit(fd_) < 0) throw std::runtime_error("Sync failed");
        int result = _close(fd_);
#else
        if (fsync(fd_) < 0) throw std::runtime_error("Sync failed");
        int result = close(fd_);
#endif
        fd_ = -1;
        if (result < 0) throw std::runtime_error("Close failed");
#ifdef _WIN32
        if (!ReplaceFileW(target.c_str(), temporary_.c_str(), nullptr, 0, nullptr, nullptr)) {
            auto error = GetLastError();
            if (error != ERROR_FILE_NOT_FOUND ||
                !MoveFileExW(temporary_.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
                throw std::runtime_error("Cannot replace " + utf8_path(target));
        }
#else
        if (rename(temporary_.c_str(), target.c_str()) < 0) throw std::runtime_error("Rename failed");
#endif
        temporary_.clear();
    }
};

inline FILE* temporary_page_file() {
#ifdef _WIN32
    auto base = std::filesystem::temp_directory_path() / L"brie-pages";
    for (int attempt = 0; attempt < 32; ++attempt) {
        auto path = temporary_name(base);
        int fd = _wopen(path.c_str(), _O_RDWR | _O_CREAT | _O_EXCL | _O_BINARY | _O_TEMPORARY | _O_NOINHERIT,
                        _S_IREAD | _S_IWRITE);
        if (fd >= 0) {
            if (auto file = _fdopen(fd, "w+b")) return file;
            _close(fd);
            return nullptr;
        }
        if (errno != EEXIST) break;
    }
    return nullptr;
#else
    return tmpfile();
#endif
}
} // namespace brie
