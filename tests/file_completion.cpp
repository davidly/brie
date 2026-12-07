#include "../src/file_completion.hpp"
#include <fstream>
#include <iostream>
#include "temp_directory.hpp"
using namespace brie;
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
struct Fixture {
    std::filesystem::path old = std::filesystem::current_path(), root;
    Fixture() {
        root = test_directory();
        std::filesystem::create_directory(root / "alpine");
        std::filesystem::create_directory(root / "nested folder");
        for (const auto& name : {"alpha.txt", "alps.cpp", "beta.txt", ".hidden", "space name.txt", "日本.txt"})
            std::ofstream(root / file_path(name)) << name;
        std::ofstream(root / "nested folder" / "inside.txt") << "nested";
        std::filesystem::current_path(root);
    }
    ~Fixture() { std::filesystem::current_path(old); std::filesystem::remove_all(root); }
};
int main() {
    try {
        Fixture fixture;
        FileCompletion files;
        files.update("");
        check(files.error.empty() && files.entries.size() == 8, "empty input lists all files and directories");
        check(files.entries.front().directory, "directories sort first");
        check(std::any_of(files.entries.begin(), files.entries.end(), [](const FileChoice& e) { return e.name == ".hidden"; }), "list dotfiles too");
        files.update("al");
        check(files.entries.size() == 3 && files.entries[0].path == "alpine/" && files.entries[1].path == "alpha.txt" && files.entries[2].path == "alps.cpp", "prefix filtering and stable order");
        files.move(1);check(files.selected == 1, "arrow selection");
        files.move(100);check(files.selected == 2, "end clamp");
        files.keep_visible(1);check(files.top == 2, "scroll selection into view");
        files.next();check(files.selected == 0, "Tab cycles choices");
        files.keep_visible(1);check(files.top == 0, "scroll back to start");
        files.move(-100);check(files.selected == 0, "start clamp");
        files.update("alpha.txt");check(files.entries.size() == 1 && files.entries[0].path == "alpha.txt", "exact file");
        files.update("nested folder/in");
        check(files.entries.size() == 1 && files.entries[0].path == "nested folder/inside.txt", "directory prefix with spaces");
        files.update(utf8_path(fixture.root / "al"));
        check(files.entries.size() == 3 && file_path(files.entries[1].path).is_absolute(), "absolute prefix completion");
#ifdef _WIN32
        files.update("nested folder\\IN");
        check(files.entries.size() == 1 && files.entries[0].path == "nested folder\\inside.txt",
              "Windows separators and case-insensitive matching");
#endif
        files.update("./sp");check(files.entries.size() == 1 && files.entries[0].path == "./space name.txt", "preserve ./ and spaces");
        files.update("日");check(files.entries.size() == 1 && files.entries[0].name == "日本.txt", "UTF-8 prefix");
        files.update("new-file");check(files.entries.empty() && files.error.empty(), "no match is not a directory error");
        files.update("absent/path");check(files.entries.empty() && !files.error.empty(), "missing directory reports error");
        files.update("beta");check(files.error.empty() && files.selected == 0 && files.top == 0, "new input resets completion state");
        check(expand_home("relative") == "relative" && expand_home("/absolute") == "/absolute", "ordinary paths are unchanged");
        if (const char* home = std::getenv("HOME")) {
            check(expand_home("~/file") == std::string(home) + "/file" && expand_home("~") == home, "current-user home expansion");
        }
        std::cout << "File completion checks passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
