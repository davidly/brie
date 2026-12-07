#pragma once
#include "document.hpp"
#include <cwchar>
#include <optional>
#include <utility>

namespace brie {
enum class CellStyle { Text, Status, Message, Selection, Comment, String, Keyword, Number, Border };
inline const char* ansi(CellStyle style) {
    switch (style) {
    case CellStyle::Status: return "\033[0;30;47m";
    case CellStyle::Message: return "\033[1;33;44m";
    case CellStyle::Selection: return "\033[0;30;46m";
    case CellStyle::Comment: return "\033[0;36;44m";
    case CellStyle::String: return "\033[0;32;44m";
    case CellStyle::Keyword: return "\033[1;33;44m";
    case CellStyle::Number: return "\033[1;35;44m";
    case CellStyle::Border: return "\033[1;37;44m";
    default: return "\033[0;37;44m";
    }
}
inline int cell_width(char32_t ch, int x = 0) {
    if (ch == U'\t') return 8 - x % 8;
#ifdef _WIN32
    if (ch <= 0xffff) {
        auto unit = static_cast<wchar_t>(ch);
        WORD type = 0;
        if (GetStringTypeW(CT_CTYPE3, &unit, 1, &type)) {
            if (type & (C3_NONSPACING | C3_VOWELMARK)) return 0;
            if (type & (C3_FULLWIDTH | C3_IDEOGRAPH)) return 2;
        }
    }
    if ((ch >= 0x1f300 && ch <= 0x1faff) || (ch >= 0x20000 && ch <= 0x3fffd)) return 2;
    return 1;
#else
    int width = wcwidth(static_cast<wchar_t>(ch));
    return width < 0 ? 1 : width;
#endif
}
struct Cell {
    std::string glyph = " ";
    CellStyle style = CellStyle::Text;
    int span = 1; // 0 denotes the trailing cell of a wide glyph
    bool operator==(const Cell& other) const {
        return glyph == other.glyph && style == other.style && span == other.span;
    }
};
class Frame {
    int width_, height_;
    std::vector<Cell> cells_;
public:
    Frame(int width = 0, int height = 0) : width_(width), height_(height),
        cells_(static_cast<size_t>(width) * static_cast<size_t>(height)) {}
    int width() const { return width_; }
    int height() const { return height_; }
    const Cell& at(int y, int x) const { return cells_[static_cast<size_t>(y * width_ + x)]; }
    void put(int y, int x, char32_t ch, CellStyle style = CellStyle::Text) {
        if (y < 0 || y >= height_ || x < 0 || x >= width_) return;
        if (ch < 32 || (ch >= 127 && ch < 160)) ch = U'?';
        int span = cell_width(ch);
        if (!span) {
            if (x > 0) {
                int previous = x - 1;
                if (!at(y, previous).span && previous) --previous;
                cells_[static_cast<size_t>(y * width_ + previous)].glyph += encode(Text(1, ch));
            }
            return;
        }
        if (x + span > width_) return;
        cells_[static_cast<size_t>(y * width_ + x)] = {encode(Text(1, ch)), style, span};
        if (span == 2) cells_[static_cast<size_t>(y * width_ + x + 1)] = {"", style, 0};
    }
    int text(int y, int x, const Text& value, CellStyle style = CellStyle::Text, int limit = -1) {
        int end = limit < 0 ? width_ : std::min(width_, x + limit);
        for (auto ch : value) {
            int span = ch == U'\t' ? 1 : cell_width(ch);
            if (x + span > end) break;
            put(y, x, ch, style); x += span;
        }
        return x;
    }
    int text(int y, int x, const std::string& value, CellStyle style = CellStyle::Text, int limit = -1) {
        try { return text(y, x, decode(value), style, limit); }
        catch (...) { return text(y, x, Text(U"[invalid UTF-8]"), style, limit); }
    }
    void fill(int y, int x, int length, char32_t ch = U' ', CellStyle style = CellStyle::Text) {
        for (int i = 0; i < length; ++i) put(y, x + i, ch, style);
    }
};

// Compare logical terminal cells, including style and wide-character ownership.
// Paint only changed spans, in one output batch. There is no clear-screen phase.
class Screen {
    Frame previous_;
    bool valid_ = false, cursor_visible_ = false;
    int cursor_y_ = -1, cursor_x_ = -1;
public:
    void invalidate() { valid_ = false; }
    Frame snapshot(int width, int height) const {
        return valid_ && previous_.width() == width && previous_.height() == height
            ? previous_ : Frame(width, height);
    }
    std::string update(Frame frame, int cursor_y, int cursor_x, bool visible = true) {
        bool full = !valid_ || previous_.width() != frame.width() || previous_.height() != frame.height();
        std::string paint;
        std::optional<CellStyle> style;
        for (int y = 0; y < frame.height(); ++y) {
            std::vector<bool> changed(static_cast<size_t>(frame.width()), full);
            if (!full) {
                for (int x = 0; x < frame.width(); ++x)
                    changed[static_cast<size_t>(x)] = !(frame.at(y, x) == previous_.at(y, x));
                // Repaint both halves whenever a wide glyph or either half changes.
                for (int x = 0; x < frame.width(); ++x) if (changed[static_cast<size_t>(x)]) {
                    if (x && (!frame.at(y, x).span || !previous_.at(y, x).span)) changed[static_cast<size_t>(x - 1)] = true;
                    if (x + 1 < frame.width() && (frame.at(y, x).span == 2 || previous_.at(y, x).span == 2)) changed[static_cast<size_t>(x + 1)] = true;
                }
            }
            for (int x = 0; x < frame.width();) {
                if (!changed[static_cast<size_t>(x)]) { ++x; continue; }
                int end = x + 1;
                while (end < frame.width() && changed[static_cast<size_t>(end)]) ++end;
                paint += "\033[" + std::to_string(y + 1) + ";" + std::to_string(x + 1) + "H";
                while (x < end) {
                    const auto& c = frame.at(y, x);
                    if (!c.span) { ++x; continue; }
                    if (!style || *style != c.style) { paint += ansi(c.style); style = c.style; }
                    paint += c.glyph; x += c.span;
                }
            }
        }
        cursor_y = std::clamp(cursor_y, 0, std::max(0, frame.height() - 1));
        cursor_x = std::clamp(cursor_x, 0, std::max(0, frame.width() - 1));
        std::string output;
        if (!paint.empty()) {
            output = "\033[?25l" + paint;
            // Always restore cursor position after writing cells, even when hidden.
            output += "\033[" + std::to_string(cursor_y + 1) + ";" + std::to_string(cursor_x + 1) + "H";
            if (visible) output += "\033[?25h";
        } else {
            if (cursor_y != cursor_y_ || cursor_x != cursor_x_)
                output += "\033[" + std::to_string(cursor_y + 1) + ";" + std::to_string(cursor_x + 1) + "H";
            if (visible != cursor_visible_) output += visible ? "\033[?25h" : "\033[?25l";
        }
        previous_ = std::move(frame); valid_ = true;
        cursor_y_ = cursor_y; cursor_x_ = cursor_x; cursor_visible_ = visible;
        return output;
    }
};
} // namespace brie
