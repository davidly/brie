#pragma once
#include "document.hpp"
#include <array>
#include <cwctype>
#include <optional>
#include <regex>

namespace brie {
struct Pos {
    size_t row = 0, col = 0;
    bool operator==(const Pos& p) const { return row == p.row && col == p.col; }
    bool operator<(const Pos& p) const { return row < p.row || (row == p.row && col < p.col); }
};
enum class Mark { None, Exclusive, Inclusive, Line, Column };
struct State { Document document; Pos cursor; size_t revision; };
struct Scrap { Text text; Mark kind = Mark::None; };
// A typing burst starts at the insertion point. Retain that boundary so typing
// at the left end of a reverse mark does not leave the new characters unmarked
// when the cursor advances. Navigation resumes the usual anchor/cursor geometry.
struct TypingMark { Pos start, cursor, anchor; Mark kind; };

struct SearchOptions { bool case_sensitive = true, regex = false; };

struct Buffer {
    Document document;
    Pos cursor{}, anchor{};
    Mark mark = Mark::None;
    std::optional<TypingMark> typing_mark;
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
    // Like Brief, the cursor may sit in virtual space past the end of a line;
    // only typing there adds the spaces needed to reach it.
    void clamp_row() { cursor.row = std::min(cursor.row, line_count() - 1); }
    // Also clamps the column, for positions restored from outside (e.g. sessions).
    void clamp() { clamp_row(); cursor.col = std::min(cursor.col, line_length(cursor.row)); }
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
        auto old_anchor = anchor;
        auto old_typing = typing_mark;
        try { fn(); }
        catch (...) {
            document = before.document; cursor = before.cursor; revision = before.revision;
            mark = old_mark; anchor = old_anchor; typing_mark = old_typing;
            throw;
        }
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
    void reset_typing() { typing_mark.reset(); }
    bool typing_selection() const {
        return typing_mark && typing_mark->kind == mark && typing_mark->cursor == cursor && typing_mark->anchor == anchor;
    }
    std::pair<Pos, Pos> mark_bounds() const {
        Pos lo = anchor, hi = cursor;
        if (mark == Mark::Column) {
            lo = {std::min(anchor.row, cursor.row), std::min(anchor.col, cursor.col)};
            hi = {std::max(anchor.row, cursor.row), std::max(anchor.col, cursor.col)};
            if (typing_selection()) {
                lo = {std::min(lo.row, typing_mark->start.row), std::min(lo.col, typing_mark->start.col)};
                hi = {std::max(hi.row, typing_mark->start.row), std::max(hi.col, typing_mark->start.col)};
            }
        } else {
            if (hi < lo) std::swap(lo, hi);
            if (typing_selection()) {
                if (typing_mark->start < lo) lo = typing_mark->start;
                if (hi < typing_mark->start) hi = typing_mark->start;
            }
        }
        return {lo, hi};
    }
    std::pair<size_t, size_t> range() const {
        auto bounds = mark_bounds();
        size_t a = offset(bounds.first), b = offset(bounds.second);
        if (mark == Mark::Inclusive && b < document.length()) ++b;
        if (mark == Mark::Line) {
            a = document.line_start(bounds.first.row);
            b = bounds.second.row + 1 < line_count() ? document.line_start(bounds.second.row + 1) : document.length();
        }
        return {a, b};
    }
    bool selected(Pos p) const {
        if (mark == Mark::None) return false;
        auto bounds = mark_bounds();
        auto lo = bounds.first, hi = bounds.second;
        if (mark == Mark::Column)
            return p.row >= lo.row && p.row <= hi.row && p.col >= lo.col && p.col <= hi.col;
        if (mark == Mark::Line) return p.row >= lo.row && p.row <= hi.row;
        return !(p < lo) && (p < hi || (mark == Mark::Inclusive && p == hi));
    }
    void clear_mark() { mark = Mark::None; reset_typing(); clamp_row(); }
    void toggle(Mark m) {
        reset_typing();
        if (mark == m) clear_mark();
        else { mark = m; clamp_row(); anchor = cursor; }
    }
    Scrap copy() const {
        if (mark == Mark::Column) {
            Text t;
            auto bounds = mark_bounds();
            auto a = bounds.first.col, b = bounds.second.col;
            auto lo = bounds.first.row, hi = bounds.second.row;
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
            auto bounds = mark_bounds();
            auto a = bounds.first.col, b = bounds.second.col;
            auto lo = bounds.first.row, hi = bounds.second.row;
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
            auto start = typing_selection() ? typing_mark->start : cursor;
            auto before = cursor;
            auto o = offset(cursor), length = line_length(cursor.row);
            // Splitting a line in virtual space adds no trailing spaces.
            size_t padding = cursor.col > length && s.front() != U'\n' ? cursor.col - length : 0;
            size_t count = overwrite && s.find(U'\n') == Text::npos && !padding
                ? std::min(s.size(), length - cursor.col) : 0;
            Text inserted(padding, U' '); inserted += s;
            document.replace(o, count, inserted);
            cursor = position(o + inserted.size());
            if (mark != Mark::None) {
                // Anchors after the insertion follow their original text. An
                // anchor at the insertion point stays before the new text.
                if (before < anchor) {
                    if (anchor.row == before.row) {
                        size_t tail = anchor.col - before.col;
                        tail = tail > count ? tail - count : 0;
                        anchor = {cursor.row, cursor.col + tail};
                    } else anchor.row += cursor.row - before.row;
                }
                typing_mark = TypingMark{start, cursor, anchor, mark};
            } else reset_typing();
        });
    }
    void erase(bool backward) {
        size_t o = offset(cursor);
        // Backspace in virtual space only moves left; the line is unchanged.
        if (mark == Mark::None && backward && cursor.col > line_length(cursor.row)) { reset_typing(); --cursor.col; return; }
        // Delete in virtual space pads to the cursor, then joins the next line there.
        if (mark == Mark::None && !backward && cursor.col > line_length(cursor.row)) {
            if (cursor.row + 1 >= line_count()) return;
            edit([&] {
                auto length = line_length(cursor.row);
                document.replace(document.line_start(cursor.row) + length, 1, Text(cursor.col - length, U' '));
                reset_typing();
            });
            return;
        }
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
        document.replace(start, length, U""); mark = Mark::None; clamp_row();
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
                auto o = offset(cursor), length = line_length(cursor.row);
                // Like typing, pasting in virtual space pads the line to the cursor.
                Text text(cursor.col > length ? cursor.col - length : 0, U' '); text += s.text;
                document.replace(o, 0, text); cursor = position(o + text.size());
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
        reset_typing(); anchor = position(a); cursor = position(z); mark = Mark::Exclusive;
    }
    void horizontal(bool right, bool word) {
        reset_typing();
        // Left/Right stay on the current line; Right moves on into virtual space.
        if (!word) {
            if (right) ++cursor.col;
            else if (cursor.col) --cursor.col;
            return;
        }
        if (mark == Mark::Column) {
            if (cursor.col >= line_length(cursor.row)) {
                if (right) ++cursor.col;
                else if (cursor.col) cursor.col = std::min(cursor.col - 1, line_length(cursor.row));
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
    static std::wstring regex_text(const Text& text, std::vector<size_t>* low_surrogates = nullptr) {
        std::wstring wide;
        wide.reserve(text.size());
        for (auto ch : text) {
            if (sizeof(wchar_t) == 2 && ch > 0xffff) {
                ch -= 0x10000;
                wide.push_back(static_cast<wchar_t>(0xd800 + (ch >> 10)));
                if (low_surrogates) low_surrogates->push_back(wide.size());
                wide.push_back(static_cast<wchar_t>(0xdc00 + (ch & 0x3ff)));
            } else wide.push_back(static_cast<wchar_t>(ch));
        }
        return wide;
    }

    std::optional<size_t> find_search(const Text& needle, size_t origin, bool reverse,
                                      bool include_current, const SearchOptions& options,
                                      const Progress& progress = {}) const {
        if (needle.empty()) return {};
        auto length = document.length();
        std::optional<std::wregex> regex;
        if (options.regex) {
            auto flags = std::regex_constants::ECMAScript;
            if (!options.case_sensitive) flags |= std::regex_constants::icase;
            regex.emplace(regex_text(needle), flags);
        }
        auto scan = [&](size_t lo, size_t hi) -> std::optional<size_t> {
            if (lo >= hi) return {};
            std::optional<size_t> result;
            if (!regex) {
                document.matches(needle, lo, hi, reverse,
                    [&](size_t pos) { result = pos; return false; }, progress, options.case_sensitive);
                return result;
            }
            auto first = document.row_at(lo), last = document.row_at(std::min(hi - 1, length));
            for (size_t row = reverse ? last : first;; reverse ? --row : ++row) {
                if (progress) progress(reverse ? last - row : row - first, last - first + 1);
                auto start = document.line_start(row);
                std::vector<size_t> low_surrogates;
                auto text = regex_text(document.read(start, document.line_length(row)), &low_surrogates);
                for (std::wsregex_iterator i(text.begin(), text.end(), *regex), end; i != end; ++i) {
                    auto pos = static_cast<size_t>(i->position());
                    auto finish = pos + static_cast<size_t>(i->length());
                    auto low = std::lower_bound(low_surrogates.begin(), low_surrogates.end(), pos);
                    if ((low != low_surrogates.end() && *low == pos) ||
                        std::binary_search(low_surrogates.begin(), low_surrogates.end(), finish))
                        continue;
                    auto offset = start + pos - static_cast<size_t>(low - low_surrogates.begin());
                    if (offset >= hi) break;
                    if (offset < lo) continue;
                    if (!reverse) return offset;
                    result = offset;
                }
                if (result || row == (reverse ? first : last)) return result;
            }
        };
        auto limit = length + (regex ? 1 : 0); // Regex anchors can match at EOF.
        if (reverse) {
            auto boundary = std::min(origin + (include_current ? 1 : 0), limit);
            auto match = scan(0, boundary);
            return match ? match : scan(boundary, limit);
        }
        auto boundary = std::min(origin + (include_current ? 0 : 1), limit);
        auto match = scan(boundary, limit);
        return match ? match : scan(0, boundary);
    }

    bool search(const Text& needle, bool reverse = false, const Progress& progress = {},
                const SearchOptions& options = {}, bool include_current = false) {
        auto result = find_search(needle, offset(cursor), reverse, include_current, options, progress);
        if (!result) return false;
        cursor = position(*result); clear_mark();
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
        if (std::filesystem::exists(file_path(name))) b.document = Document::load(file_path(name), b.crlf, threshold, progress);
        return b;
    }
    void save(const std::string& name, const Progress& progress = {}) {
        auto target = std::filesystem::absolute(file_path(name));
        if (std::filesystem::is_symlink(target)) target = std::filesystem::canonical(target);
        AtomicFile output(target);
        output.preserve_permissions(target);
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
            output.write(raw);
            return true;
        });
        if (progress) progress(written_chars, document.length());
        output.replace(target);
        path = name; saved = revision;
    }
};
} // namespace brie
