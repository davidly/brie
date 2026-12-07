#pragma once
#include "editor.hpp"
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace brie {
inline std::filesystem::path session_path() {
#ifdef _WIN32
    auto local = windows_env(L"LOCALAPPDATA");
    if (local.is_absolute()) return local / "brie/session.state";
    auto home = home_directory();
    return home.empty() ? std::filesystem::path() : home / "AppData/Local/brie/session.state";
#else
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
            !file_path(session.path).is_absolute() ||
            !std::filesystem::is_regular_file(file_path(session.path))) return {};
        auto r = std::stoull(row), c = std::stoull(col);
        session.cursor = {static_cast<size_t>(r), static_cast<size_t>(c)};
        if (session.cursor.row != r || session.cursor.col != c) return {};
        return session;
    } catch (...) { return {}; }
}
inline void write_session(const std::filesystem::path& path, const Buffer& buffer) noexcept {
    if (path.empty() || buffer.path.empty()) return;
    try {
        auto file = std::filesystem::absolute(file_path(buffer.path)).lexically_normal();
        if (!std::filesystem::is_regular_file(file)) return;
        std::filesystem::create_directories(path.parent_path());
        AtomicFile output(path);
        std::ostringstream record;
        record << "brie-session-1\n" << std::quoted(utf8_path(file)) << '\n'
               << buffer.cursor.row << ' ' << buffer.cursor.col << '\n';
        output.write(record.str());
        output.replace(path);
    } catch (...) {}
}
}
