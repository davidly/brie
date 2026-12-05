#include "../src/session.hpp"
#include <iostream>
using namespace brie;
void check(bool ok) { if (!ok) throw std::runtime_error("Session check failed"); }
int main() {
    char pattern[] = "/tmp/brie-session-test-XXXXXX";
    auto dir = mkdtemp(pattern);
    check(dir != nullptr);
    auto root = std::filesystem::path(dir);
    try {
        auto file = root / "a \"quoted\" file.txt";
        std::ofstream(file) << "first\nsecond line\n";
        auto state = root / "state/session.state";
        check(!read_session(state));
        auto buffer = Buffer::load(file.string());
        buffer.cursor = {1, 6};
        write_session(state, buffer);
        auto session = read_session(state);
        check(session && session->path == file && session->cursor == buffer.cursor);
        auto restored = Buffer::load(session->path);
        restored.cursor = {999, 999}; restored.clamp();
        check(restored.cursor.row == 2 && restored.cursor.col == 0);
        Buffer unnamed;
        write_session(state, unnamed);
        check(read_session(state)->path == file);
        std::filesystem::remove(file);
        check(!read_session(state));
        std::ofstream(state) << "brie-session-1\n\"/tmp/file\"\n-1 0\n";
        check(!read_session(state));
        std::ofstream(state) << "garbage";
        check(!read_session(state));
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
        std::filesystem::remove_all(root);
    } catch (...) { std::filesystem::remove_all(root); throw; }
    std::cout << "Session checks passed\n";
}
