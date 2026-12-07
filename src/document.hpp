#pragma once

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <limits>
#include <filesystem>
#include <fstream>
#include <functional>
#include <list>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "platform.hpp"

namespace brie {
using Text = std::u32string;
using Progress = std::function<void(size_t, size_t)>;

inline Text decode(const std::string& s) {
    Text out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        auto lead = static_cast<unsigned char>(s[i++]);
        char32_t cp = lead, minimum = 0;
        int count = 0;
        if (lead >= 0xc2 && lead <= 0xdf) { cp = lead & 31; count = 1; minimum = 0x80; }
        else if (lead >= 0xe0 && lead <= 0xef) { cp = lead & 15; count = 2; minimum = 0x800; }
        else if (lead >= 0xf0 && lead <= 0xf4) { cp = lead & 7; count = 3; minimum = 0x10000; }
        else if (lead >= 0x80) throw std::runtime_error("Invalid UTF-8");
        while (count--) {
            if (i == s.size()) throw std::runtime_error("Truncated UTF-8");
            auto c = static_cast<unsigned char>(s[i++]);
            if ((c & 0xc0) != 0x80) throw std::runtime_error("Invalid UTF-8 continuation");
            cp = (cp << 6) | (c & 63);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
            throw std::runtime_error("Invalid Unicode scalar");
        out += cp;
    }
    return out;
}

inline std::string encode(const Text& s) {
    std::string out;
    out.reserve(s.size());
    for (auto cp : s) {
        if (cp < 0x80) out += static_cast<char>(cp);
        else if (cp < 0x800) {
            out += static_cast<char>(0xc0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 63));
        } else if (cp <= 0xffff && !(cp >= 0xd800 && cp <= 0xdfff)) {
            out += static_cast<char>(0xe0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 63));
            out += static_cast<char>(0x80 | (cp & 63));
        } else if (cp >= 0x10000 && cp <= 0x10ffff) {
            out += static_cast<char>(0xf0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 63));
            out += static_cast<char>(0x80 | ((cp >> 6) & 63));
            out += static_cast<char>(0x80 | (cp & 63));
        } else throw std::runtime_error("Invalid Unicode scalar");
    }
    return out;
}

struct Utf8Metrics { size_t chars = 0, newlines = 0; };
// Validate and count without allocating decoded text. Logs are usually ASCII;
// inspect eight ASCII bytes together using unaligned-safe, portable word loads.
inline Utf8Metrics measure_utf8(std::string_view raw) {
    Utf8Metrics result;
    constexpr uint64_t high = 0x8080808080808080ULL;
    constexpr uint64_t low = 0x7f7f7f7f7f7f7f7fULL;
    constexpr uint64_t ones = 0x0101010101010101ULL;
    size_t i = 0;
    while (i < raw.size()) {
        while (raw.size() - i >= sizeof(uint64_t)) {
            uint64_t word;
            std::memcpy(&word, raw.data() + i, sizeof(word));
            if (word & high) break;
            if ((word - ones) & ~word & high) throw std::runtime_error("Binary files are not supported");
            auto x = word ^ (ones * static_cast<unsigned char>('\n'));
            // Unlike the zero-byte existence test above, this mask marks each
            // equal byte exactly, without cross-byte borrow false positives.
            auto equal = ~(((x & low) + low) | x | low);
            result.newlines += static_cast<size_t>(((equal >> 7) * ones) >> 56);
            result.chars += sizeof(word); i += sizeof(word);
        }
        if (i == raw.size()) break;
        auto lead = static_cast<unsigned char>(raw[i++]);
        if (!lead) throw std::runtime_error("Binary files are not supported");
        char32_t cp = lead, minimum = 0;
        int remaining = 0;
        if (lead >= 0xc2 && lead <= 0xdf) { cp = lead & 31; remaining = 1; minimum = 0x80; }
        else if (lead >= 0xe0 && lead <= 0xef) { cp = lead & 15; remaining = 2; minimum = 0x800; }
        else if (lead >= 0xf0 && lead <= 0xf4) { cp = lead & 7; remaining = 3; minimum = 0x10000; }
        else if (lead >= 0x80) throw std::runtime_error("Invalid UTF-8");
        while (remaining--) {
            if (i == raw.size()) throw std::runtime_error("Truncated UTF-8");
            auto next = static_cast<unsigned char>(raw[i++]);
            if ((next & 0xc0) != 0x80) throw std::runtime_error("Invalid UTF-8 continuation");
            cp = (cp << 6) | (next & 63);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
            throw std::runtime_error("Invalid Unicode scalar");
        ++result.chars;
        if (cp == U'\n') ++result.newlines;
    }
    return result;
}
// Preserve lone CR characters, remove only the CR in CRLF, and compact in place.
inline size_t normalize_crlf(char* bytes, size_t length, bool& crlf) {
    size_t read = 0, write = 0;
    while (read < length) {
        auto found = static_cast<const char*>(std::memchr(bytes + read, '\r', length - read));
        size_t at = found ? static_cast<size_t>(found - bytes) : length;
        size_t count = at - read;
        if (write != read && count) std::memmove(bytes + write, bytes + read, count);
        write += count;
        if (!found) break;
        if (at + 1 < length && bytes[at + 1] == '\n') crlf = true;
        else bytes[write++] = '\r';
        read = at + 1;
    }
    return write;
}

// All offsets and lengths are 64-bit on supported builds. Text lives in immutable
// UTF-8 pages. Small stores are in memory; crossing the threshold spills them to
// an unlinked temporary file, shared by the current document and its undo roots.
class PageStore {
public:
    static constexpr size_t page_bytes = 64 * 1024;
    static constexpr size_t default_threshold = 16 * 1024 * 1024;
    static constexpr size_t cache_limit = 8 * 1024 * 1024;
    struct Page { size_t offset, bytes, chars, newlines; };
    struct Decoded {
        Text text;
        std::vector<size_t> breaks;
        size_t cost() const { return sizeof(Decoded) + 160 + text.capacity() * sizeof(char32_t) + breaks.capacity() * sizeof(size_t); }
    };
private:
    size_t threshold_, length_ = 0;
    std::string memory_;
    FILE* file_ = nullptr;
    struct Entry { size_t key; std::shared_ptr<const Decoded> data; };
    mutable std::list<Entry> cache_;
    mutable std::unordered_map<size_t, std::list<Entry>::iterator> lookup_;
    mutable size_t cache_bytes_ = 0;

    static void write_at(FILE* file, std::string_view s, size_t offset) {
#ifdef _WIN32
        if (_fseeki64(file, static_cast<__int64>(offset), SEEK_SET) ||
            fwrite(s.data(), 1, s.size(), file) != s.size())
            throw std::runtime_error("Cannot write Brie paging file (check free disk space)");
#else
        size_t done = 0;
        while (done < s.size()) {
            auto n = pwrite(fileno(file), s.data() + done, s.size() - done, static_cast<off_t>(offset + done));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) throw std::runtime_error("Cannot write Brie paging file (check free disk space)");
            done += static_cast<size_t>(n);
        }
#endif
    }
    void spill() {
        if (file_) return;
        FILE* temp = temporary_page_file();
        if (!temp) throw std::runtime_error("Cannot create Brie paging file");
        try { write_at(temp, memory_, 0); }
        catch (...) { fclose(temp); throw; }
        file_ = temp;
        std::string().swap(memory_);
    }
public:
    explicit PageStore(size_t threshold = default_threshold) : threshold_(threshold) {
        if (!threshold_) spill();
    }
    ~PageStore() { if (file_) fclose(file_); }
    PageStore(const PageStore&) = delete;
    PageStore& operator=(const PageStore&) = delete;
    bool paged() const { return file_ != nullptr; }
    size_t cache_bytes() const { return cache_bytes_; }
    size_t backing_bytes() const { return length_; }
    void prepare_load(size_t bytes) {
        if (file_) return;
        if (bytes > threshold_) spill();
        else memory_.reserve(bytes);
    }
    // The loader has already validated raw bytes and computed these metrics.
    Page append_utf8(std::string_view raw, Utf8Metrics metrics) {
        if (!file_ && length_ + raw.size() > threshold_) spill();
        Page page{length_, raw.size(), metrics.chars, metrics.newlines};
        if (file_) write_at(file_, raw, length_);
        else memory_.append(raw.data(), raw.size());
        length_ += raw.size();
        return page;
    }
    Page append(const Text& text) {
        auto raw = encode(text);
        return append_utf8(raw, {text.size(), static_cast<size_t>(std::count(text.begin(), text.end(), U'\n'))});
    }
    std::shared_ptr<const Decoded> get(const Page& page) const {
        auto it = lookup_.find(page.offset);
        if (it != lookup_.end()) {
            cache_.splice(cache_.begin(), cache_, it->second);
            return it->second->data;
        }
        std::string raw(page.bytes, '\0');
        if (!file_) raw.assign(memory_, page.offset, page.bytes);
        else {
#ifdef _WIN32
            if (_fseeki64(file_, static_cast<__int64>(page.offset), SEEK_SET) ||
                fread(raw.data(), 1, page.bytes, file_) != page.bytes)
                throw std::runtime_error("Cannot read Brie paging file");
#else
            size_t done = 0;
            while (done < page.bytes) {
                auto n = pread(fileno(file_), raw.data() + done, page.bytes - done,
                               static_cast<off_t>(page.offset + done));
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) throw std::runtime_error("Cannot read Brie paging file");
                done += static_cast<size_t>(n);
            }
#endif
        }
        auto data = std::make_shared<Decoded>();
        data->text = decode(raw);
        for (size_t i = 0; i < data->text.size(); ++i)
            if (data->text[i] == U'\n') data->breaks.push_back(i);
        while (!cache_.empty() && cache_bytes_ + data->cost() > cache_limit) {
            auto last = std::prev(cache_.end());
            cache_bytes_ -= last->data->cost();
            lookup_.erase(last->key);
            cache_.erase(last);
        }
        cache_.push_front({page.offset, data});
        lookup_[page.offset] = cache_.begin();
        cache_bytes_ += data->cost();
        return data;
    }
};

// Persistent implicit treap: subtree character/newline counts provide navigation
// without a per-line index. A leaf piece refers to a range in a bounded-size page.
// Editing clones only the path to a change. Undo holds a shared root, not text.
class Document {
    struct Piece { PageStore::Page page; size_t start, length, newlines; };
    struct Node;
    using Root = std::shared_ptr<const Node>;
    struct Node {
        Piece piece;
        Root left, right;
        uint64_t priority;
        size_t chars, newlines;
        Node(Piece p, Root l, Root r, uint64_t pri)
            : piece(p), left(std::move(l)), right(std::move(r)), priority(pri),
              chars(size(left) + p.length + size(right)),
              newlines(breaks(left) + p.newlines + breaks(right)) {}
    };
    std::shared_ptr<PageStore> store_;
    Root root_;
    static size_t size(const Root& n) { return n ? n->chars : 0; }
    static size_t breaks(const Root& n) { return n ? n->newlines : 0; }
    static uint64_t priority() {
        static uint64_t state = 0x42524945;
        state ^= state << 13; state ^= state >> 7; state ^= state << 17;
        return state;
    }
    static Root node(Piece p, Root l = {}, Root r = {}) {
        return std::make_shared<Node>(p, std::move(l), std::move(r), priority());
    }
    static Root clone(const Root& n, Root l, Root r) {
        return std::make_shared<Node>(n->piece, std::move(l), std::move(r), n->priority);
    }
    static Root merge(Root a, Root b) {
        if (!a) return b;
        if (!b) return a;
        if (a->priority > b->priority) return clone(a, a->left, merge(a->right, b));
        return clone(b, merge(a, b->left), b->right);
    }
    Piece subpiece(const Piece& p, size_t start, size_t length) const {
        auto data = store_->get(p.page);
        auto first = std::lower_bound(data->breaks.begin(), data->breaks.end(), p.start + start);
        auto last = std::lower_bound(first, data->breaks.end(), p.start + start + length);
        return {p.page, p.start + start, length, static_cast<size_t>(last - first)};
    }
    std::pair<Root, Root> split(Root n, size_t at) const {
        if (!n) return {};
        auto left = size(n->left);
        if (at < left) {
            auto parts = split(n->left, at);
            return {parts.first, merge(parts.second, clone(n, {}, n->right))};
        }
        if (at > left + n->piece.length) {
            auto parts = split(n->right, at - left - n->piece.length);
            return {merge(clone(n, n->left, {}), parts.first), parts.second};
        }
        auto within = at - left;
        Root a = n->left, b = n->right;
        if (within) a = merge(a, node(subpiece(n->piece, 0, within)));
        if (within < n->piece.length)
            b = merge(node(subpiece(n->piece, within, n->piece.length - within)), b);
        return {a, b};
    }
    Root added(const Text& text) {
        Root result;
        // At most 64 KiB of UTF-8 in each page, even for four-byte code points.
        constexpr size_t chunk = PageStore::page_bytes / 4;
        for (size_t i = 0; i < text.size(); i += chunk) {
            auto page = store_->append(text.substr(i, chunk));
            result = merge(result, node({page, 0, page.chars, page.newlines}));
        }
        return result;
    }
    // Cartesian-tree construction allocates each initial node once, in linear
    // time, with the same random-priority invariant used by persistent edits.
    static Root indexed(const std::vector<Piece>& pieces) {
        if (pieces.empty()) return {};
        const size_t none = pieces.size();
        struct Link { size_t left, right; uint64_t rank; };
        std::vector<Link> links;
        std::vector<size_t> stack;
        links.reserve(pieces.size()); stack.reserve(pieces.size());
        for (size_t i = 0; i < pieces.size(); ++i) {
            links.push_back({none, none, priority()});
            size_t last = none;
            while (!stack.empty() && links[stack.back()].rank < links[i].rank) {
                last = stack.back(); stack.pop_back();
            }
            links[i].left = last;
            if (!stack.empty()) links[stack.back()].right = i;
            stack.push_back(i);
        }
        auto build = [&](auto&& self, size_t i) -> Root {
            if (i == none) return {};
            return std::make_shared<Node>(pieces[i], self(self, links[i].left), self(self, links[i].right), links[i].rank);
        };
        return build(build, stack.front());
    }
    using Visitor = std::function<bool(const Text&, size_t, size_t, size_t)>;
    bool visit(const Root& n, size_t base, size_t start, size_t end,
               bool reverse, const Visitor& fn) const {
        if (!n || end <= base || start >= base + n->chars) return true;
        auto offset = base + size(n->left);
        auto piece_end = offset + n->piece.length;
        auto piece = [&]() {
            if (end <= offset || start >= piece_end) return true;
            auto lo = std::max(start, offset), hi = std::min(end, piece_end);
            auto data = store_->get(n->piece.page);
            return fn(data->text, n->piece.start + lo - offset, hi - lo, lo);
        };
        if (reverse)
            return visit(n->right, piece_end, start, end, true, fn) && piece() &&
                   visit(n->left, base, start, end, true, fn);
        return visit(n->left, base, start, end, false, fn) && piece() &&
               visit(n->right, piece_end, start, end, false, fn);
    }
    size_t nth_break(const Root& n, size_t index, size_t base) const {
        auto left_breaks = breaks(n->left), left_chars = size(n->left);
        if (index < left_breaks) return nth_break(n->left, index, base);
        index -= left_breaks;
        if (index < n->piece.newlines) {
            auto data = store_->get(n->piece.page);
            auto first = std::lower_bound(data->breaks.begin(), data->breaks.end(), n->piece.start);
            return base + left_chars + first[static_cast<ptrdiff_t>(index)] - n->piece.start;
        }
        return nth_break(n->right, index - n->piece.newlines, base + left_chars + n->piece.length);
    }
    size_t prefix_breaks(const Root& n, size_t at) const {
        if (!n || !at) return 0;
        auto left = size(n->left);
        if (at <= left) return prefix_breaks(n->left, at);
        if (at >= left + n->piece.length)
            return breaks(n->left) + n->piece.newlines + prefix_breaks(n->right, at - left - n->piece.length);
        auto data = store_->get(n->piece.page);
        auto first = std::lower_bound(data->breaks.begin(), data->breaks.end(), n->piece.start);
        auto last = std::lower_bound(first, data->breaks.end(), n->piece.start + at - left);
        return breaks(n->left) + static_cast<size_t>(last - first);
    }
public:
    explicit Document(size_t threshold = PageStore::default_threshold)
        : store_(std::make_shared<PageStore>(threshold)) {
        static_assert(sizeof(size_t) >= 8 && sizeof(std::streamoff) >= 8, "Brie requires 64-bit file offsets");
#ifndef _WIN32
        static_assert(sizeof(off_t) >= 8, "Brie requires 64-bit positional I/O");
#endif
    }
    size_t length() const { return size(root_); }
    size_t line_count() const { return breaks(root_) + 1; }
    bool paged() const { return store_->paged(); }
    size_t cache_bytes() const { return store_->cache_bytes(); }
    size_t backing_bytes() const { return store_->backing_bytes(); }
    size_t line_start(size_t row) const {
        row = std::min(row, line_count() - 1);
        return row ? nth_break(root_, row - 1, 0) + 1 : 0;
    }
    size_t line_length(size_t row) const {
        auto start = line_start(row);
        return row + 1 < line_count() ? line_start(row + 1) - start - 1 : length() - start;
    }
    size_t row_at(size_t offset) const { return prefix_breaks(root_, std::min(offset, length())); }
    Text read(size_t start, size_t count) const {
        start = std::min(start, length()); count = std::min(count, length() - start);
        Text result;
        result.reserve(count);
        chunks(start, count, [&](const Text& t, size_t p, size_t n, size_t) {
            result.append(t, p, n); return true;
        });
        return result;
    }
    char32_t at(size_t offset) const { auto t = read(offset, 1); return t.empty() ? U'\0' : t[0]; }
    void chunks(size_t start, size_t count, const Visitor& fn, bool reverse = false) const {
        start = std::min(start, length()); count = std::min(count, length() - start);
        // Pin a root: a visitor may construct a new document version.
        auto root = root_;
        visit(root, 0, start, start + count, reverse, fn);
    }
    template<class Predicate> size_t skip_while(size_t start, bool reverse, Predicate predicate) const {
        start = std::min(start, length());
        size_t result = start;
        chunks(reverse ? 0 : start, reverse ? start : length() - start,
               [&](const Text& text, size_t p, size_t n, size_t offset) {
            for (size_t i = 0; i < n; ++i) {
                size_t local = reverse ? n - i - 1 : i;
                if (!predicate(text[p + local])) return false;
                result = reverse ? offset + local : offset + local + 1;
            }
            return true;
        }, reverse);
        return result;
    }
    void replace(size_t start, size_t count, const Text& text) {
        start = std::min(start, length()); count = std::min(count, length() - start);
        auto replacement = added(text);
        auto parts = split(root_, start);
        auto tail = split(parts.second, count);
        auto next = merge(merge(parts.first, replacement), tail.second);
        root_ = std::move(next);
    }
    // KMP carries match state across pages and pieces. Memory is O(pattern), not
    // file size. Reverse traversal searches from the cursor toward the start.
    bool matches(const Text& pattern, size_t lo, size_t hi, bool reverse,
                 const std::function<bool(size_t)>& found, const Progress& progress = {},
                 bool case_sensitive = true) const {
        hi = std::min(hi, length());
        if (pattern.empty() || lo >= hi || pattern.size() > length()) return true;
        auto fold = [case_sensitive](char32_t ch) {
            if (case_sensitive || ch > std::numeric_limits<wint_t>::max()) return ch;
            return static_cast<char32_t>(std::towlower(static_cast<wint_t>(ch)));
        };
        Text needle = pattern;
        if (!case_sensitive) std::transform(needle.begin(), needle.end(), needle.begin(), fold);
        if (reverse) std::reverse(needle.begin(), needle.end());
        std::vector<size_t> failure(needle.size());
        for (size_t i = 1, j = 0; i < needle.size(); ++i) {
            while (j && needle[i] != needle[j]) j = failure[j - 1];
            if (needle[i] == needle[j]) ++j;
            failure[i] = j;
        }
        size_t matched = 0, scanned = 0;
        bool completed = true;
        auto end = hi + std::min(pattern.size() - 1, length() - hi);
        chunks(lo, end - lo, [&](const Text& text, size_t start, size_t count, size_t offset) {
            if (progress) progress(scanned, end - lo);
            scanned += count;
            for (size_t i = 0; i < count; ++i) {
                size_t local = reverse ? count - i - 1 : i;
                char32_t c = fold(text[start + local]);
                while (matched && c != needle[matched]) matched = failure[matched - 1];
                if (c == needle[matched]) ++matched;
                if (matched == needle.size()) {
                    size_t pos = reverse ? offset + local : offset + local + 1 - needle.size();
                    matched = failure[matched - 1];
                    if (pos >= lo && pos < hi && !found(pos)) { completed = false; return false; }
                }
            }
            return true;
        }, reverse);
        return completed;
    }
    // Dense replacements are packed into new pages, rather than creating one
    // tree node per match. Even millions of matches use O(file/pages) metadata.
    std::pair<Document, size_t> replaced(const Text& needle, const Text& replacement, const Progress& progress = {}) const {
        bool any = false;
        matches(needle, 0, length(), false, [&](size_t) { any = true; return false; }, progress);
        if (!any) return {*this, 0};
        Document result = *this;
        result.root_.reset(); // append output pages to the same bounded backing store
        Text pending;
        constexpr size_t chunk = PageStore::page_bytes / 4;
        auto emit = [&](const Text& text, size_t start, size_t count) {
            while (count) {
                auto n = std::min(count, chunk - pending.size());
                pending.append(text, start, n); start += n; count -= n;
                if (pending.size() == chunk) {
                    result.root_ = merge(result.root_, result.added(pending));
                    pending.clear();
                }
            }
        };
        auto copy_range = [&](size_t start, size_t count) {
            chunks(start, count, [&](const Text& text, size_t p, size_t n, size_t) {
                emit(text, p, n); return true;
            });
        };
        size_t consumed = 0, count = 0;
        matches(needle, 0, length(), false, [&](size_t pos) {
            if (pos < consumed) return true;
            copy_range(consumed, pos - consumed);
            emit(replacement, 0, replacement.size());
            consumed = pos + needle.size(); ++count;
            return true;
        }, progress);
        copy_range(consumed, length() - consumed);
        if (!pending.empty()) result.root_ = merge(result.root_, result.added(pending));
        return {std::move(result), count};
    }
    static Document load(const std::filesystem::path& name, bool& crlf,
                         size_t threshold = PageStore::default_threshold, const Progress& progress = {}) {
        std::ifstream input(name, std::ios::binary);
        if (!input) throw std::runtime_error("Cannot open " + utf8_path(name));
        input.seekg(0, std::ios::end);
        auto end = input.tellg();
        if (end < 0) throw std::runtime_error("Cannot determine file size: " + utf8_path(name));
        auto total = static_cast<size_t>(end);
        input.seekg(0);
        Document doc(threshold);
        doc.store_->prepare_load(total);
        std::vector<Piece> pieces;
        pieces.reserve(total / PageStore::page_bytes + 1);
        std::vector<char> block(PageStore::page_bytes);
        size_t scanned = 0, carry = 0;
        crlf = false;
        if (progress) progress(0, total);
        while (scanned < total || carry) {
            auto wanted = std::min(block.size() - carry, total - scanned);
            input.read(block.data() + carry, static_cast<std::streamsize>(wanted));
            auto n = static_cast<size_t>(input.gcount());
            if (n != wanted) throw std::runtime_error("File was truncated or unreadable while indexing: " + utf8_path(name));
            scanned += n;
            size_t length = carry + n, cut = length;
            if (scanned < total && cut) {
                // Keep a trailing CR until its next byte is known. Likewise,
                // never split a multi-byte Unicode scalar across stored pages.
                if (block[cut - 1] == '\r') --cut;
                if (cut) {
                    size_t lead = cut - 1;
                    while (lead && (static_cast<unsigned char>(block[lead]) & 0xc0) == 0x80) --lead;
                    auto c = static_cast<unsigned char>(block[lead]);
                    size_t required = c < 0x80 ? 1 : c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 1;
                    if (cut - lead < required) cut = lead;
                }
            }
            auto normalized = normalize_crlf(block.data(), cut, crlf);
            if (normalized) {
                std::string_view raw(block.data(), normalized);
                auto page = doc.store_->append_utf8(raw, measure_utf8(raw));
                pieces.push_back({page, 0, page.chars, page.newlines});
            }
            carry = length - cut;
            if (carry) std::memmove(block.data(), block.data() + cut, carry);
            if (progress) progress(scanned, total);
        }
        if (input.bad()) throw std::runtime_error("Read failed: " + utf8_path(name));
        doc.root_ = indexed(pieces);
        return doc;
    }
};
} // namespace brie
