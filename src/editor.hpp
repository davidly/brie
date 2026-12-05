#pragma once
#include "document.hpp"
#include <array>
#include <cwctype>
#include <optional>
#include <sys/stat.h>

namespace brie {
struct Pos {
    size_t row = 0, col = 0;
    bool operator==(const Pos& p) const { return row == p.row && col == p.col; }
    bool operator<(const Pos& p) const { return row < p.row || (row == p.row && col < p.col); }
};
enum class Mark { None, Exclusive, Inclusive, Line, Column };
struct State { Document document; Pos cursor; size_t revision; };
struct Scrap { Text text; Mark kind = Mark::None; };

struct Buffer {
    Document document;
    Pos cursor{}, anchor{};
    Mark mark = Mark::None;
    std::string path;
    bool crlf = false;
    size_t revision = 0, saved = 0, serial = 0;
    std::vector<State> undo_stack, redo_stack;
    std::array<std::optional<Pos>, 10> bookmarks{};

    explicit Buffer(size_t threshold = PageStore::default_threshold) : document(threshold) {}
    bool dirty() const { return revision != saved; }
    size_t line_count() const { return document.line_count(); }
    size_t line_length(size_t row) const { return document.line_length(row); }
    Text line(size_t row, size_t col = 0, size_t count = 256) const {
        auto length = line_length(row);
        col = std::min(col, length);
        return document.read(document.line_start(row) + col, std::min(count, length - col));
    }
    void clamp() {
        cursor.row = std::min(cursor.row, line_count() - 1);
        if (mark != Mark::Column) cursor.col = std::min(cursor.col, line_length(cursor.row));
    }
    // Convenience for small callers/tests. Interactive commands never call this.
    Text text() const { return document.read(0, document.length()); }
    void assign(const Text& t) { document.replace(0, document.length(), t); clamp(); }
    size_t offset(Pos p) const {
        p.row = std::min(p.row, line_count() - 1);
        return document.line_start(p.row) + std::min(p.col, line_length(p.row));
    }
    Pos position(size_t n) const {
        n = std::min(n, document.length());
        auto row = document.row_at(n);
        return {row, n - document.line_start(row)};
    }
    // Commands either commit fully, or restore their pre-command root/history.
    // This also handles paging-file write failures during multi-row operations.
    template<class Fn> void edit(Fn fn) {
        State before{document, cursor, revision};
        auto old_mark = mark;
        try { fn(); }
        catch (...) { document = before.document; cursor = before.cursor; revision = before.revision; mark = old_mark; throw; }
        undo_stack.push_back(std::move(before));
        if (undo_stack.size() > 500) undo_stack.erase(undo_stack.begin());
        redo_stack.clear();
        revision = ++serial;
    }
    bool undo(bool redo = false) {
        auto& from = redo ? redo_stack : undo_stack;
        auto& to = redo ? undo_stack : redo_stack;
        if (from.empty()) return false;
        to.push_back({document, cursor, revision});
        auto state = std::move(from.back()); from.pop_back();
        document = std::move(state.document); cursor = state.cursor; revision = state.revision;
        clear_mark();
        return true;
    }
    std::pair<size_t, size_t> range() const {
        size_t a = offset(anchor), b = offset(cursor);
        if (a > b) std::swap(a, b);
        if (mark == Mark::Inclusive && b < document.length()) ++b;
        if (mark == Mark::Line) {
            auto lo = std::min(anchor.row, cursor.row), hi = std::max(anchor.row, cursor.row);
            a = document.line_start(lo);
            b = hi + 1 < line_count() ? document.line_start(hi + 1) : document.length();
        }
        return {a, b};
    }
    bool selected(Pos p) const {
        if (mark == Mark::None) return false;
        if (mark == Mark::Column)
            return p.row >= std::min(anchor.row, cursor.row) && p.row <= std::max(anchor.row, cursor.row) &&
                   p.col >= std::min(anchor.col, cursor.col) && p.col <= std::max(anchor.col, cursor.col);
        // Compare positions directly; rendering a mark must not seek for every cell.
        Pos lo = anchor, hi = cursor;
        if (hi < lo) std::swap(lo, hi);
        if (mark == Mark::Line) return p.row >= lo.row && p.row <= hi.row;
        return !(p < lo) && (p < hi || (mark == Mark::Inclusive && p == hi));
    }
    void clear_mark() { mark = Mark::None; clamp(); }
    void toggle(Mark m) {
        if (mark == m) clear_mark();
        else { mark = m; clamp(); anchor = cursor; }
    }
    Scrap copy() const {
        if (mark == Mark::Column) {
            Text t;
            auto a = std::min(anchor.col, cursor.col), b = std::max(anchor.col, cursor.col);
            auto lo = std::min(anchor.row, cursor.row), hi = std::max(anchor.row, cursor.row);
            for (size_t r = lo; r <= hi; ++r) {
                if (r > lo) t += U'\n';
                auto part = line(r, a, b - a + 1);
                part.resize(b - a + 1, U' ');
                t += part;
            }
            return {std::move(t), Mark::Column};
        }
        if (mark == Mark::None) return {line(cursor.row, 0, line_length(cursor.row)) + U'\n', Mark::Line};
        auto r = range();
        auto t = document.read(r.first, r.second - r.first);
        if (mark == Mark::Line && (t.empty() || t.back() != U'\n')) t += U'\n';
        return {std::move(t), mark};
    }
    void erase_mark() {
        if (mark == Mark::Column) {
            size_t a = std::min(anchor.col, cursor.col), b = std::max(anchor.col, cursor.col);
            auto lo = std::min(anchor.row, cursor.row), hi = std::max(anchor.row, cursor.row);
            for (size_t r = hi;; --r) {
                auto length = line_length(r);
                if (a < length) document.replace(document.line_start(r) + a, std::min(b - a + 1, length - a), U"");
                if (r == lo) break;
            }
            cursor = {lo, a};
        } else {
            auto r = range(); document.replace(r.first, r.second - r.first, U""); cursor = position(r.first);
        }
        clear_mark();
    }
    void insert(const Text& s, bool overwrite = false) {
        if (s.empty()) return;
        edit([&] {
            if (mark != Mark::None) erase_mark();
            auto o = offset(cursor);
            size_t count = overwrite && s.find(U'\n') == Text::npos ? std::min(s.size(), line_length(cursor.row) - cursor.col) : 0;
            document.replace(o, count, s); cursor = position(o + s.size());
        });
    }
    void erase(bool backward) {
        size_t o = offset(cursor);
        if (mark == Mark::None && ((backward && !o) || (!backward && o == document.length()))) return;
        edit([&] {
            if (mark != Mark::None) erase_mark();
            else { if (backward) --o; document.replace(o, 1, U""); cursor = position(o); }
        });
    }
    void erase_line_unrecorded() {
        auto start = document.line_start(cursor.row), length = line_length(cursor.row);
        if (cursor.row + 1 < line_count()) ++length;
        else if (cursor.row) { --start; ++length; }
        document.replace(start, length, U""); mark = Mark::None; clamp();
    }
    void delete_line() { edit([&] { erase_line_unrecorded(); }); }
    void delete_to_end() {
        auto length = line_length(cursor.row) - std::min(cursor.col, line_length(cursor.row));
        if (length) edit([&] { document.replace(offset(cursor), length, U""); mark = Mark::None; });
    }
    void cut(Scrap& scrap) {
        auto next = copy();
        edit([&] { if (mark == Mark::None) erase_line_unrecorded(); else erase_mark(); });
        scrap = std::move(next);
    }
    void paste(const Scrap& s) {
        if (s.text.empty()) return;
        if (s.kind != Mark::Column) {
            // Keep the original cursor in undo history for line pastes.
            edit([&] {
                if (mark != Mark::None) erase_mark();
                else if (s.kind == Mark::Line) cursor.col = 0;
                auto o = offset(cursor); document.replace(o, 0, s.text); cursor = position(o + s.text.size());
            });
            return;
        }
        edit([&] {
            if (mark != Mark::None) erase_mark();
            auto start = cursor;
            size_t off = 0, row = cursor.row;
            while (true) {
                auto end = s.text.find(U'\n', off);
                auto part = s.text.substr(off, end == Text::npos ? Text::npos : end - off);
                if (row >= line_count()) document.replace(document.length(), 0, U"\n");
                auto length = line_length(row);
                if (length < start.col) part.insert(0, start.col - length, U' ');
                document.replace(document.line_start(row) + std::min(start.col, length), 0, part);
                ++row;
                if (end == Text::npos) break;
                off = end + 1;
            }
            cursor = start;
        });
    }
    void word_mark() {
        auto word = [](char32_t c) { return std::iswalnum(static_cast<wint_t>(c)) || c == U'_'; };
        auto o = offset(cursor), a = o, z = o;
        if (cursor.col >= line_length(cursor.row) || !word(document.at(o))) return;
        a = document.skip_while(o, true, word);
        z = document.skip_while(o, false, word);
        anchor = position(a); cursor = position(z); mark = Mark::Exclusive;
    }
    void horizontal(bool right, bool word) {
        if (mark == Mark::Column) {
            if (!word || cursor.col >= line_length(cursor.row)) {
                if (right) ++cursor.col;
                else if (cursor.col) {
                    --cursor.col;
                    if (word) cursor.col = std::min(cursor.col, line_length(cursor.row));
                }
                return;
            }
            if (!right && !cursor.col) return;
        }
        auto o = offset(cursor), length = document.length();
        auto is_word = [](char32_t c) { return std::iswalnum(static_cast<wint_t>(c)) || c == U'_'; };
        auto space = [this](char32_t c) {
            return (mark != Mark::Column || c != U'\n') && std::iswspace(static_cast<wint_t>(c));
        };
        if (right) {
            if (o < length) ++o;
            if (word) {
                o = document.skip_while(o, false, is_word);
                o = document.skip_while(o, false, space);
            }
        } else {
            if (o) --o;
            if (word) {
                if (o < length && space(document.at(o))) {
                    auto first = document.skip_while(o + 1, true, space);
                    o = first ? first - 1 : 0;
                }
                o = document.skip_while(o, true, is_word);
            }
        }
        cursor = position(o);
    }
    bool search(const Text& needle, bool reverse = false, const Progress& progress = {}) {
        if (needle.empty()) return false;
        auto o = offset(cursor), length = document.length();
        std::optional<size_t> result;
        auto found = [&](size_t p) { result = p; return false; };
        if (reverse) {
            document.matches(needle, 0, o, true, found, progress);
            if (!result) document.matches(needle, o, length, true, found, progress);
        } else {
            auto next = std::min(o + 1, length);
            document.matches(needle, next, length, false, found, progress);
            if (!result) document.matches(needle, 0, next, false, found, progress);
        }
        if (!result) return false;
        cursor = position(*result); mark = Mark::None;
        return true;
    }
    size_t replace_all(const Text& needle, const Text& replacement, const Progress& progress = {}) {
        if (needle.empty()) return 0;
        auto result = document.replaced(needle, replacement, progress);
        if (!result.second) return 0;
        edit([&] { document = std::move(result.first); clear_mark(); });
        return result.second;
    }
    static Buffer load(const std::string& name, size_t threshold = PageStore::default_threshold, const Progress& progress = {}) {
        Buffer b(threshold); b.path = name;
        if (std::filesystem::exists(name)) b.document = Document::load(name, b.crlf, threshold, progress);
        return b;
    }
    void save(const std::string& name, const Progress& progress = {}) {
        auto target = std::filesystem::absolute(name);
        if (std::filesystem::is_symlink(target)) target = std::filesystem::canonical(target);
        std::string pattern = target.string() + ".brie-XXXXXX";
        std::vector<char> temp(pattern.begin(), pattern.end()); temp.push_back(0);
        int fd = mkstemp(temp.data());
        if (fd < 0) throw std::runtime_error("Cannot create temporary file for " + name);
        try {
            struct stat st{};
            if (stat(target.c_str(), &st) == 0) {
                if (fchmod(fd, st.st_mode & 0777) < 0) throw std::runtime_error("Cannot preserve permissions");
            } else {
                mode_t mask = umask(0); umask(mask);
                if (fchmod(fd, 0666 & ~mask) < 0) throw std::runtime_error("Cannot set permissions");
            }
            size_t written_chars = 0;
            document.chunks(0, document.length(), [&](const Text& text, size_t p, size_t n, size_t) {
                if (progress) progress(written_chars, document.length());
                written_chars += n;
                auto raw = encode(text.substr(p, n));
                if (crlf) {
                    std::string expanded;
                    for (char c : raw) { if (c == '\n') expanded += '\r'; expanded += c; }
                    raw = std::move(expanded);
                }
                size_t done = 0;
                while (done < raw.size()) {
                    auto written = ::write(fd, raw.data() + done, raw.size() - done);
                    if (written < 0 && errno == EINTR) continue;
                    if (written <= 0) throw std::runtime_error("Write failed");
                    done += static_cast<size_t>(written);
                }
                return true;
            });
            if (progress) progress(written_chars, document.length());
            if (fsync(fd) < 0) throw std::runtime_error("Sync failed");
            int result = close(fd); fd = -1;
            if (result < 0) throw std::runtime_error("Close failed");
            if (rename(temp.data(), target.c_str()) < 0) throw std::runtime_error("Rename failed");
        } catch (...) { if (fd >= 0) close(fd); unlink(temp.data()); throw; }
        path = name; saved = revision;
    }
};
} // namespace brie
