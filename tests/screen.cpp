#include "../src/screen.hpp"
#include <iostream>
#include <clocale>
using namespace brie;
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
    setlocale(LC_ALL, "");
    try {
        Screen screen;
        Frame frame(80, 24);
        frame.text(2, 1, "unchanged source text");
        auto first = screen.update(frame, 2, 1);
        check(first.find("\033[2J") == std::string::npos, "initial paint must not clear screen");
        check(screen.update(frame, 2, 1).empty(), "identical frame must emit nothing");
        check(screen.update(frame, 2, 2) == "\033[3;3H", "cursor-only update must not repaint cells");
        frame.put(2, 3, U'c', CellStyle::Selection);
        auto changed = screen.update(frame, 2, 3);
        check(changed.find("unchanged source text") == std::string::npos && changed.size() < 70, "selection must only paint changed cells");
        frame.put(2, 3, U'c');
        auto unmark = screen.update(frame, 2, 3);
        check(unmark.find(ansi(CellStyle::Text)) != std::string::npos, "unmark must restore original color");
        Frame wide(12, 3); wide.text(0, 0, U"日本e\u0301");
        Screen unicode; unicode.update(wide, 1, 0);
        auto narrow = Frame(12, 3); narrow.text(0, 0, "abcd");
        auto replaced = unicode.update(narrow, 1, 0);
        check(replaced.find("abcd ") != std::string::npos, "wide glyph and combining text must be erased together");
        auto again = unicode.update(wide, 1, 0);
        check(again.find(encode(U"日本e\u0301")) != std::string::npos, "wide and combining glyph rendering");
        unicode.invalidate();
        check(!unicode.update(wide, 1, 0).empty(), "shell return must repaint invalidated frame");
        Frame small(1, 1); small.text(0, 0, U"日");
        check(small.at(0, 0).glyph == " ", "clip wide character in tiny terminal");
        check(!unicode.update(small, 10, 10).empty(), "resize and cursor clipping");
        std::cout << "Incremental screen checks passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
