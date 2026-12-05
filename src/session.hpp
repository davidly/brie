#pragma once
#include "editor.hpp"
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <unistd.h>

namespace brie {
inline std::filesystem::path session_path() {
#ifndef __APPLE__
    if (const char* state = std::getenv("XDG_STATE_HOME"))
        if (std::filesystem::path(state).is_absolute())
            return std::filesystem::path(state) / "brie/session.state";
#endif
    const char* home = std::getenv("HOME");
    if (!home || !*home) return {};
#ifdef __APPLE__
    return std::filesystem::path(home) / "Library/Application Support/brie/session.state";
#else
    return std::filesystem::path(home) / ".local/state/brie/session.state";
#endif
}
struct Session { std::string path; Pos cursor; };
inline std::optional<Session> read_session(const std::filesystem::path& path) {
    try {
        std::ifstream input(path);
        Session session;
        std::string version, row, col, extra;
        if (!(input >> version >> std::quoted(session.path) >> row >> col) ||
            version != "brie-session-1" || (input >> extra) ||
            row.empty() || col.empty() ||
            row.find_first_not_of("0123456789") != std::string::npos ||
            col.find_first_not_of("0123456789") != std::string::npos ||
            !std::filesystem::path(session.path).is_absolute() ||
            !std::filesystem::is_regular_file(session.path)) return {};
        auto r = std::stoull(row), c = std::stoull(col);
        session.cursor = {static_cast<size_t>(r), static_cast<size_t>(c)};
        if (session.cursor.row != r || session.cursor.col != c) return {};
        return session;
    } catch (...) { return {}; }
}
inline void write_session(const std::filesystem::path& path, const Buffer& buffer) noexcept {
    if (path.empty() || buffer.path.empty()) return;
    std::string temporary;
    try {
        auto file = std::filesystem::absolute(buffer.path).lexically_normal().string();
        if (!std::filesystem::is_regular_file(file)) return;
        std::filesystem::create_directories(path.parent_path());
        auto pattern = path.string() + ".XXXXXX";
        std::vector<char> name(pattern.begin(), pattern.end());
        name.push_back('\0');
        int fd = mkstemp(name.data());
        if (fd < 0) return;
        close(fd);
        temporary = name.data();
        std::ofstream output(temporary, std::ios::trunc);
        output << "brie-session-1\n" << std::quoted(file) << '\n'
               << buffer.cursor.row << ' ' << buffer.cursor.col << '\n';
        output.close();
        if (!output) throw std::runtime_error("Cannot write session");
        std::filesystem::rename(temporary, path);
    } catch (...) {
        if (!temporary.empty()) { std::error_code error; std::filesystem::remove(temporary, error); }
    }
}
}
