#include "../src/session.hpp"
#include <iostream>
#include "temp_directory.hpp"
using namespace brie;
void check(bool ok) { if (!ok) throw std::runtime_error("Session check failed"); }
int main() {
    auto root = test_directory();
    try {
#ifdef _WIN32
        auto file = root / file_path("a 日本 file.txt");
#else
        auto file = root / "a \"quoted\" file.txt";
#endif
        std::ofstream(file) << "first\nsecond line\n";
        auto state = root / "state/session.state";
        check(!read_session(state));
        auto buffer = Buffer::load(utf8_path(file));
        buffer.cursor = {1, 6};
        write_session(state, buffer);
        auto session = read_session(state);
        check(session && file_path(session->path) == file && session->cursor == buffer.cursor);
        auto restored = Buffer::load(session->path);
        restored.cursor = {999, 999}; restored.clamp();
        check(restored.cursor.row == 2 && restored.cursor.col == 0);
        Buffer unnamed;
        write_session(state, unnamed);
        check(file_path(read_session(state)->path) == file);
        std::filesystem::remove(file);
        check(!read_session(state));
        std::ofstream(state) << "brie-session-1\n\"/tmp/file\"\n-1 0\n";
        check(!read_session(state));
        std::ofstream(state) << "garbage";
        check(!read_session(state));
#ifdef _WIN32
        SetEnvironmentVariableW(L"LOCALAPPDATA", root.c_str());
        check(session_path() == root / "brie/session.state");
#else
        setenv("HOME", root.c_str(), 1);
        setenv("XDG_STATE_HOME", "/tmp/custom-state", 1);
#ifdef __APPLE__
        check(session_path() == root / "Library/Application Support/brie/session.state");
#else
        check(session_path() == "/tmp/custom-state/brie/session.state");
        setenv("XDG_STATE_HOME", "relative", 1);
        check(session_path() == root / ".local/state/brie/session.state");
        setenv("XDG_STATE_HOME", "", 1);
        check(session_path() == root / ".local/state/brie/session.state");
#endif
#endif
        std::filesystem::remove_all(root);
    } catch (...) { std::filesystem::remove_all(root); throw; }
    std::cout << "Session checks passed\n";
}
