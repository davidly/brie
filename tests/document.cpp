#include "../src/editor.hpp"
#include <iostream>
#include <chrono>
#include <random>
#include <sys/resource.h>
using namespace brie;
void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
struct TemporaryDirectory {
    std::string path;
    TemporaryDirectory() {
        char name[] = "/tmp/brie-storage-XXXXXX";
        auto made = mkdtemp(name);
        if (!made) throw std::runtime_error("Cannot create test directory");
        path = made;
    }
    ~TemporaryDirectory() { std::filesystem::remove_all(path); }
};
void compare(const Document& doc, const Text& expected) {
    check(doc.read(0, doc.length()) == expected, "content mismatch");
    check(doc.length() == expected.size(), "character count mismatch");
    size_t row = 0, start = 0;
    for (size_t i = 0; i <= expected.size(); ++i) {
        if (i == expected.size() || expected[i] == U'\n') {
            check(doc.line_start(row) == start, "line start mismatch");
            check(doc.line_length(row) == i - start, "line length mismatch");
            ++row; start = i + 1;
        }
    }
    check(doc.line_count() == row, "line count mismatch");
    for (size_t i = 0; i <= expected.size(); i += 13) {
        auto count = static_cast<size_t>(std::count(expected.begin(), expected.begin() + static_cast<ptrdiff_t>(i), U'\n'));
        check(doc.row_at(i) == count, "offset to row mismatch");
    }
}
void randomized(size_t threshold) {
    std::mt19937 random(12345);
    Document doc(threshold);
    Text expected;
    std::vector<std::pair<Document, Text>> snapshots;
    for (int iteration = 0; iteration < 1800; ++iteration) {
        size_t p = random() % (expected.size() + 1), n = random() % 17;
        Text added;
        const Text alphabet = U"abc\n\té日本🌍";
        for (size_t i = 0, length = random() % 20; i < length; ++i) added += alphabet[random() % alphabet.size()];
        if (iteration % 43 == 0) snapshots.push_back({doc, expected});
        doc.replace(p, n, added); expected.replace(p, n, added);
        compare(doc, expected);
        Text needle = iteration % 2 ? U"a" : U"日本";
        size_t lo = random() % (expected.size() + 1), hi = lo + random() % (expected.size() - lo + 1);
        std::vector<size_t> matches;
        doc.matches(needle, lo, hi, false, [&](size_t pos) { matches.push_back(pos); return true; });
        std::vector<size_t> reference;
        for (size_t pos = expected.find(needle, lo); pos != Text::npos && pos < hi; pos = expected.find(needle, pos + 1)) reference.push_back(pos);
        check(matches == reference, "streaming search range mismatch");
        matches.clear();
        doc.matches(needle, lo, hi, true, [&](size_t pos) { matches.push_back(pos); return true; });
        std::reverse(reference.begin(), reference.end());
        check(matches == reference, "reverse streaming search mismatch");
    }
    for (const auto& snapshot : snapshots) compare(snapshot.first, snapshot.second);
}
void boundaries() {
    TemporaryDirectory dir;
    auto name = dir.path + "/boundary.txt";
    std::string raw(65535, 'x'); raw += "🌍\r\n";
    raw += std::string(65532, 'y') + "\r\nlast\r";
    { std::ofstream f(name, std::ios::binary); f << raw; }
    auto buffer = Buffer::load(name, 0);
    check(buffer.crlf, "CRLF detection at read boundary");
    check(buffer.document.paged(), "forced paging");
    check(buffer.line_count() == 3, "boundary line count");
    check(buffer.line_length(0) == 65536, "UTF-8 crossing input blocks");
    buffer.cursor = {0, 65534};
    check(buffer.search(U"x🌍\nyy"), "search across page and newline boundary");
    check(buffer.cursor.col == 65534, "wrapped boundary search location");
    buffer.cursor = {1, 2}; check(buffer.search(U"x🌍\nyy", true), "reverse boundary search");
    buffer.cursor = {2, 4}; buffer.insert(U"é");
    buffer.save(name);
    auto roundtrip = Buffer::load(name, 0);
    check(roundtrip.text() == buffer.text(), "streamed CRLF save");
    std::filesystem::permissions(name, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
    buffer.insert(U"!"); buffer.save(name);
    check((std::filesystem::status(name).permissions() & std::filesystem::perms::owner_exec) == std::filesystem::perms::none, "save permissions");
    // Snapshot storage remains valid if the source is truncated or overwritten.
    { std::ofstream f(name); f << "changed externally"; }
    check(buffer.line_count() == 3 && buffer.line(0, 65535, 1) == U"🌍", "source snapshot isolation");
    check(buffer.document.cache_bytes() <= PageStore::cache_limit, "cache bound");
    Document dense(0); dense.replace(0, 0, Text(200000, U'a'));
    auto replaced = dense.replaced(U"aa", U"b\n");
    check(replaced.second == 100000 && replaced.first.line_count() == 100001, "dense nonoverlapping replacements");
    check(replaced.first.length() == 200000, "replacement length");
    auto removed = dense.replaced(U"aa", U"");
    check(removed.first.length() == 0 && removed.first.line_count() == 1, "replace entire document with empty text");
    Buffer undo(0); undo.insert(U"needle"); undo.insert(U"x"); undo.undo();
    check(undo.replace_all(U"missing", U"x") == 0, "no-match replace");
    check(undo.undo(true) && undo.text() == U"needlex", "no-match replace preserves redo");
    // Spill an initially small store and keep old undo roots usable.
    Buffer spill(32); spill.insert(U"abc"); spill.insert(Text(1000, U'日'));
    check(spill.document.paged(), "automatic spill after growth");
    spill.undo(); check(spill.text() == U"abc", "undo after spill");
}
void cancellation() {
    TemporaryDirectory dir;
    auto name = dir.path + "/cancel.txt";
    Buffer b(0);
    b.insert(Text(100000, U'a'));
    b.save(name);
    b.insert(U"changed");
    auto original = b.text();
    auto abort = [](size_t, size_t) { throw std::runtime_error("cancelled for test"); };
    bool cancelled = false;
    try { b.replace_all(U"aa", U"b", abort); } catch (...) { cancelled = true; }
    check(cancelled && b.text() == original && b.dirty(), "cancel replacement leaves buffer intact");
    cancelled = false;
    try { b.save(name, abort); } catch (...) { cancelled = true; }
    check(cancelled && b.dirty(), "cancel save preserves dirty state");
    check(Buffer::load(name).text() == Text(100000, U'a'), "cancel save preserves destination");
    size_t entries = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir.path)) { (void)entry; ++entries; }
    check(entries == 1, "cancel save removes temporary output");
    cancelled = false;
    try { Buffer::load(name, 0, abort); } catch (...) { cancelled = true; }
    check(cancelled, "cancel initial indexing");
    auto before = b.cursor;
    cancelled = false;
    try { b.search(U"not-present", false, abort); } catch (...) { cancelled = true; }
    check(cancelled && b.cursor == before && b.text() == original, "cancel search preserves cursor and text");
    // Roll back a command which has already modified a persistent root.
    auto history = b.undo_stack.size();
    try { b.edit([&] { b.document.replace(0, 1, U"oops"); throw std::runtime_error("I/O failed"); }); } catch (...) {}
    check(b.text() == original && b.undo_stack.size() == history, "failed edit is atomic");
}
void multipage() {
    Document doc(0);
    Text expected;
    for (size_t i = 0; i < 6000; ++i) expected += U"aé日本🌍 line with spaces\n";
    doc.replace(0, 0, expected);
    auto old = doc;
    std::mt19937 random(567);
    for (size_t i = 0; i < 100; ++i) {
        size_t p = random() % expected.size(), n = random() % 500;
        Text added = i % 2 ? U"replacement\n日本\n" : U"";
        doc.replace(p, n, added); expected.replace(p, n, added);
        check(doc.read(p, 1000) == expected.substr(p, 1000), "multipage edit");
    }
    compare(doc, expected);
    check(old.line_count() == 6001, "large immutable snapshot");
    Buffer word(0); word.insert(Text(100000, U'x') + U"  tail");
    word.cursor = {0, 50000}; word.word_mark();
    check(word.anchor.col == 0 && word.cursor.col == 100000, "word mark across pages");
    word.mark = Mark::None; word.cursor = {0, 50000}; word.horizontal(true, true);
    check(word.cursor.col == 100002, "word right across pages");
    word.horizontal(false, true); check(word.cursor.col == 0, "word left across pages");
}
void gigabyte() {
    TemporaryDirectory dir;
    auto name = dir.path + "/large.log";
    const std::string row = "2026-12-05 INFO event abcdefghijklmnopqrstuvwxyz 0123456789 padding\n";
    const size_t rows = (size_t(1) << 30) / row.size() + 1;
    std::string block;
    for (size_t i = 0; i < 16384; ++i) block += row;
    {
        std::ofstream f(name, std::ios::binary);
        size_t left = rows;
        while (left) { auto n = std::min(left, size_t(16384)); f.write(block.data(), static_cast<std::streamsize>(n * row.size())); left -= n; }
        f << "UNIQUE-END-MARKER\n";
        check(static_cast<bool>(f), "write gigabyte fixture");
    }
    block.clear(); block.shrink_to_fit();
    auto start = std::chrono::steady_clock::now();
    auto buffer = Buffer::load(name);
    auto indexed = std::chrono::steady_clock::now();
    check(buffer.document.paged(), "gigabyte file should be paged");
    check(buffer.line_count() == rows + 2, "gigabyte exact line count");
    check(buffer.search(U"UNIQUE-END-MARKER"), "search through one GiB");
    check(buffer.cursor.row == rows, "gigabyte search position");
    auto searched = std::chrono::steady_clock::now();
    buffer.insert(U"edited ");
    check(buffer.line(rows) == U"edited UNIQUE-END-MARKER", "edit near gigabyte EOF");
    check(buffer.undo() && buffer.line(rows) == U"UNIQUE-END-MARKER", "gigabyte undo");
    check(buffer.undo(true), "gigabyte redo");
    buffer.cursor = {rows / 2, 16}; buffer.toggle(Mark::Exclusive); buffer.cursor.col += 5;
    auto scrap = buffer.copy();
    Buffer small; small.paste(scrap);
    check(small.text() == decode(row.substr(16, 5)), "copy small slice out of gigabyte file");
    buffer.mark = Mark::None; buffer.cursor = {rows / 2, 0}; buffer.insert(U"MIDDLE\n");
    auto save_start = std::chrono::steady_clock::now();
    buffer.save(name);
    auto saved = std::chrono::steady_clock::now();
    check(!buffer.dirty(), "gigabyte streamed save");
    // Do not re-load the whole file to validate save: seek to the edited locations.
    { std::ifstream f(name, std::ios::binary); f.seekg(static_cast<std::streamoff>((rows / 2) * row.size())); std::string got; std::getline(f, got); check(got == "MIDDLE", "saved middle insertion");
      f.seekg(-32, std::ios::end); std::string tail((std::istreambuf_iterator<char>(f)), {}); check(tail.find("edited UNIQUE-END-MARKER\n") != std::string::npos, "saved tail insertion"); }
    check(buffer.undo() && buffer.dirty(), "undo remains available after gigabyte save");
    check(buffer.document.cache_bytes() <= PageStore::cache_limit, "gigabyte cache bound");
    struct rusage usage{}; getrusage(RUSAGE_SELF, &usage);
#ifdef __APPLE__
    auto peak = static_cast<size_t>(usage.ru_maxrss);
#else
    auto peak = static_cast<size_t>(usage.ru_maxrss) * 1024;
#endif
    std::cout << "Gigabyte fixture: " << rows * row.size() << " bytes, " << rows + 2
              << " lines; peak RSS " << peak / (1024 * 1024) << " MiB\n";
    auto seconds = [](auto a, auto b) { return std::chrono::duration<double>(b - a).count(); };
    std::cout << "Index " << seconds(start, indexed) << " s; search " << seconds(indexed, searched)
              << " s; save " << seconds(save_start, saved) << " s\n";
    check(peak < 160 * 1024 * 1024, "gigabyte memory ceiling exceeded");
}
int main(int argc, char**) {
    try {
        if (argc > 1) gigabyte();
        else { randomized(PageStore::default_threshold); randomized(0); boundaries(); multipage(); cancellation(); }
        std::cout << "Paged document checks passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
