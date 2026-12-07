#pragma once
#include "platform.hpp"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace brie {
inline std::string expand_home(const std::string& path) {
    if (path == "~" || path.compare(0, 2, "~/") == 0
#ifdef _WIN32
        || path.compare(0, 2, "~\\") == 0
#endif
       ) {
        auto home = home_directory();
        if (!home.empty()) return utf8_path(home) + path.substr(1);
    }
    return path;
}
struct FileChoice {
    std::string name; // list label, relative to the directory being completed
    std::string path; // preserve the user's relative/absolute/tilde prefix
    bool directory;
};
// This lists directory metadata only; completion never opens file contents.
class FileCompletion {
public:
    std::vector<FileChoice> entries;
    size_t selected = 0, top = 0;
    std::string error;

    void update(std::string input) {
        entries.clear(); selected = top = 0; error.clear();
        if (input == "~") input += '/';
#ifdef _WIN32
        auto slash = input.find_last_of("/\\");
        if (slash == std::string::npos && input.size() >= 2 && input[1] == ':') slash = 1;
#else
        auto slash = input.find_last_of('/');
#endif
        std::string prefix = slash == std::string::npos ? "" : input.substr(0, slash + 1);
        std::string stem = slash == std::string::npos ? input : input.substr(slash + 1);
        auto directory = file_path(prefix.empty() ? "." : expand_home(prefix));
        std::error_code ec;
        std::filesystem::directory_iterator it(directory, ec), end;
        if (ec) { error = "Cannot list directory: " + ec.message(); return; }
#ifdef _WIN32
        auto filter = file_path(stem).native();
#endif
        while (it != end) {
            auto filename = it->path().filename();
            auto name = utf8_path(filename);
#ifdef _WIN32
            const auto& native = filename.native();
            int count = static_cast<int>(filter.size());
            bool match = !count || (native.size() >= filter.size() &&
                CompareStringOrdinal(native.data(), count, filter.data(), count, TRUE) == CSTR_EQUAL);
#else
            bool match = name.compare(0, stem.size(), stem) == 0;
#endif
            if (match) {
                std::error_code type_error;
                bool is_dir = it->is_directory(type_error);
                entries.push_back({name + (is_dir ? "/" : ""), prefix + name + (is_dir ? "/" : ""), is_dir});
            }
            it.increment(ec);
            if (ec) { entries.clear(); error = "Cannot list directory: " + ec.message(); return; }
        }
        std::sort(entries.begin(), entries.end(), [](const FileChoice& a, const FileChoice& b) {
            if (a.directory != b.directory) return a.directory;
            return a.name < b.name;
        });
        // An exact file name should be the initial choice even if other names
        // with that prefix sort ahead of it (for example, directories).
        auto exact = std::find_if(entries.begin(), entries.end(), [&](const FileChoice& e) { return e.path == input; });
        if (exact != entries.end()) selected = static_cast<size_t>(exact - entries.begin());
    }
    void move(int delta) {
        if (entries.empty()) return;
        if (delta < 0) { auto step = static_cast<size_t>(-delta); selected = selected > step ? selected - step : 0; }
        else selected += std::min(static_cast<size_t>(delta), entries.size() - selected - 1);
    }
    void next() { if (!entries.empty()) selected = (selected + 1) % entries.size(); }
    void keep_visible(size_t rows) {
        rows = std::max(size_t(1), rows);
        if (entries.empty()) { top = 0; return; }
        if (selected < top) top = selected;
        if (selected >= top + rows) top = selected - rows + 1;
        top = std::min(top, entries.size() > rows ? entries.size() - rows : 0);
    }
};
} // namespace brie
