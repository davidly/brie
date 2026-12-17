#include "terminal.hpp"
#include "screen.hpp"
#include "panes.hpp"
#include "file_completion.hpp"
#include "terminal_setup.hpp"
#include "session.hpp"
#include <iomanip>
#include <chrono>
#ifdef _WIN32
#include <process.h>
#else
#include <sys/wait.h>
#endif
using namespace brie;
namespace {
// Deliberately small, language-neutral lexer. Selection colors take precedence.
std::vector<CellStyle> colors(const Text& line) {
 std::vector<CellStyle> result(line.size(),CellStyle::Text);
 const std::vector<Text> keywords={U"auto",U"bool",U"break",U"case",U"catch",U"char",U"class",U"const",U"continue",U"def",U"delete",U"double",U"else",U"enum",U"false",U"float",U"for",U"from",U"fn",U"if",U"import",U"in",U"int",U"let",U"namespace",U"new",U"None",U"nullptr",U"private",U"public",U"return",U"self",U"static",U"struct",U"switch",U"template",U"throw",U"true",U"try",U"typedef",U"using",U"var",U"void",U"while"};
 auto word=[](char32_t c){return std::iswalnum(static_cast<wint_t>(c))||c==U'_';};
 for(size_t i=0;i<line.size();) {
  size_t start=i; CellStyle color=CellStyle::Text;
  if(line[i]==U'#'||(line[i]==U'/'&&i+1<line.size()&&line[i+1]==U'/')) {color=CellStyle::Comment;i=line.size();}
  else if(line[i]==U'"'||line[i]==U'\'') {auto quote=line[i++];while(i<line.size()){auto c=line[i++];if(c==U'\\'&&i<line.size())++i;else if(c==quote)break;}color=CellStyle::String;}
  else if(word(line[i])) {while(i<line.size()&&word(line[i]))++i;auto token=line.substr(start,i-start);if(std::find(keywords.begin(),keywords.end(),token)!=keywords.end())color=CellStyle::Keyword;else if(line[start]>=U'0'&&line[start]<=U'9')color=CellStyle::Number;}
  else ++i;
  std::fill(result.begin()+static_cast<long>(start),result.begin()+static_cast<long>(i),color);
 }
 return result;
}
struct View { size_t buffer=0,top=0,left=0; };
class App {
 Terminal term;
 Screen screen;
 std::vector<Buffer> buffers;
 std::vector<View> views{{}};
 PaneLayout panes;
 size_t active=0;
 enum class WindowCommand { None, Switch, Split, Close };
 WindowCommand window_command = WindowCommand::None;
 bool zoom=false,insert=true,option=false,running=true;
 size_t page_threshold=PageStore::default_threshold;
 int width=80,height=24,repeat=0,last=None;
 Scrap scrap;
 Text needle;
 SearchOptions search_options;
 std::string message;
 Buffer& b(){return buffers[views[active].buffer];}
 PaneRect pane(size_t index) const {
    if (zoom) return {0, 0, width, std::max(0, height - 1)};
    return panes.rectangles(width, height - 1)[index];
 }
 int pane_height() const { return std::max(1, pane(active).height - 2); }
 static PaneDirection direction(int key) {
    return key == Up ? PaneDirection::Up : key == Down ? PaneDirection::Down : key == Left ? PaneDirection::Left : PaneDirection::Right;
 }
 void dimensions() {
    auto dim = term.size(); width = std::max(1, dim.first); height = std::max(1, dim.second);
 }
 void present(Frame frame, int y, int x, bool visible = true) {
    auto output = screen.update(std::move(frame), y, x, visible);
    term.paint(output);
 }
 Progress operation(const std::string& label) {
    auto last_update = std::make_shared<std::chrono::steady_clock::time_point>();
    return [this, label, last_update](size_t done, size_t total) {
        auto now = std::chrono::steady_clock::now();
        if (done < total && now - *last_update < std::chrono::milliseconds(100)) return;
        *last_update = now; term.check_cancel(option); dimensions();
        auto frame = screen.snapshot(width, height);
        frame.fill(height - 1, 0, width, U' ', CellStyle::Message);
        frame.text(height - 1, 0, " " + label + " " + std::to_string(total ? done * 100 / total : 100) + "%  (Esc cancels)", CellStyle::Message);
        present(std::move(frame), height - 1, 0, false);
    };
 }
 void draw(const std::optional<std::string>& prompt = {}, FileCompletion* completion = nullptr, const Text& after_cursor = {}) {
    dimensions();
    Frame frame(width, height);
    int cursor_y = 0, cursor_x = 0;
    auto rectangles = panes.rectangles(width, height - 1);
    for (size_t vi = 0; vi < views.size(); ++vi) {
        if (zoom && vi != active) continue;
        auto layout = zoom ? PaneRect{0, 0, width, std::max(0, height - 1)} : rectangles[vi];
        if (layout.height < 2 || layout.width < 3) continue;
        int content_width = layout.width - 2, left = layout.left, right = left + layout.width - 1;
        auto& v = views[vi]; auto& buf = buffers[v.buffer];
        int h = std::max(0, layout.height - 2), bottom = layout.top + layout.height - 1;
        CellStyle border = vi == active ? CellStyle::Border : CellStyle::Text;
        frame.fill(layout.top, left, layout.width, U'═', border);
        frame.put(layout.top, left, U'╔', border); frame.put(layout.top, right, U'╗', border);
        auto name = buf.path.empty() ? std::string("[untitled]") : utf8_path(file_path(buf.path).filename());
        auto title = decode(" " + name + (buf.dirty() ? " *" : "") + " ");
        int title_width = 0; for (auto c : title) title_width += cell_width(c);
        frame.text(layout.top, left + std::max(1, (layout.width - title_width) / 2), title, border, layout.width - 2);
        frame.fill(bottom, left, layout.width, U'░', border);
        frame.put(bottom, left, U'╚', border); frame.put(bottom, right, U'╝', border);
        if (vi == active && h) {
            if (buf.cursor.row < v.top) v.top = buf.cursor.row;
            if (buf.cursor.row >= v.top + static_cast<size_t>(h)) v.top = buf.cursor.row - static_cast<size_t>(h) + 1;
            if (buf.cursor.col < v.left) v.left = buf.cursor.col;
            if (buf.cursor.col >= v.left + static_cast<size_t>(content_width))
                v.left = buf.cursor.col - static_cast<size_t>(content_width - 1);
            auto cursor_column = [&] {
                auto prefix = buf.line(buf.cursor.row, v.left, buf.cursor.col - v.left);
                int x = 0; for (auto c : prefix) x += cell_width(c, x);
                auto end = std::max(v.left, buf.line_length(buf.cursor.row));
                if (buf.cursor.col > end) x += static_cast<int>(buf.cursor.col - end);
                return x;
            };
            int cx = cursor_column();
            while (cx >= content_width && v.left < buf.cursor.col) { ++v.left; cx = cursor_column(); }
            cursor_y = layout.top + 1 + static_cast<int>(buf.cursor.row - v.top); cursor_x = left + cx + 1;
        }
        if (layout.width > 4) {
            frame.put(bottom, left + 1, U'◄', border); frame.put(bottom, right - 1, U'►', border);
            auto length = std::max(buf.line_length(buf.cursor.row), v.left + static_cast<size_t>(content_width));
            int track = layout.width - 4;
            int thumb = std::max(1, static_cast<int>(static_cast<double>(content_width) / static_cast<double>(std::max(size_t(1), length)) * track));
            int at = static_cast<int>(static_cast<double>(v.left) / static_cast<double>(std::max(size_t(1), length)) * track);
            frame.fill(bottom, left + 2 + std::min(track - 1, at), std::min(thumb, track - std::min(track - 1, at)), U'▓', border);
        }
        for (int r = 0; r < h; ++r) {
            int y = layout.top + 1 + r;
            frame.put(y, left, U'║', border);
            size_t row = v.top + static_cast<size_t>(r); int used = 0;
            if (row < buf.line_count()) {
                auto text = buf.line(row, v.left, static_cast<size_t>(content_width) * 4);
                auto syntax = colors(text); size_t rendered = 0;
                for (size_t col = 0; col < text.size(); ++col) {
                    auto ch = text[col]; int n = cell_width(ch, used);
                    if (used + n > content_width) break;
                    auto style = buf.selected({row, v.left + col}) ? CellStyle::Selection : syntax[col];
                    if (ch == U'\t') frame.fill(y, left + used + 1, n, U' ', style);
                    else frame.put(y, left + used + 1, ch, style);
                    used += n; rendered = col + 1;
                }
                if (buf.mark == Mark::Column && rendered == text.size() && v.left + text.size() >= buf.line_length(row)) {
                    auto col = std::max(v.left, buf.line_length(row));
                    while (used < content_width) {
                        frame.put(y, left + used + 1, U' ', buf.selected({row, col++}) ? CellStyle::Selection : CellStyle::Text); ++used;
                    }
                }
            }
            // The right border doubles as a narrow DOS-style scrollbar.
            char32_t glyph = U'░';
            if (r == 0) glyph = U'▲'; else if (r == h - 1) glyph = U'▼';
            else {
                int track = std::max(1, h - 2);
                int thumb = std::max(1, static_cast<int>(static_cast<double>(h) / static_cast<double>(std::max(buf.line_count(), static_cast<size_t>(h))) * track));
                int at = static_cast<int>(static_cast<double>(v.top) / static_cast<double>(std::max(size_t(1), buf.line_count())) * track);
                if (r - 1 >= at && r - 1 < at + thumb) glyph = U'▓';
            }
            frame.put(y, right, glyph, border);
        }
    }
    auto& buf = b();
    std::string mode = buf.mark == Mark::None ? "" : buf.mark == Mark::Column ? " COL" : buf.mark == Mark::Line ? " LINE" : buf.mark == Mark::Inclusive ? " MARK" : " MARK-A";
    std::string status = " BRIE  Line: " + std::to_string(buf.cursor.row + 1) + "/" + std::to_string(buf.line_count()) +
        "  Col: " + std::to_string(buf.cursor.col + 1) + "  " + (insert ? "INS" : "OVR") + mode + "  " + (buf.crlf ? "CRLF" : "LF") + (buf.document.paged() ? " PAGED" : "");
    frame.fill(height - 1, 0, width, U' ', CellStyle::Status);
    int end = frame.text(height - 1, 0, status, CellStyle::Status);
    const std::string help_hint = width >= 8 ? "F12 Help" : width >= 3 ? "F12" : "?";
    int help_x = std::max(0, width - static_cast<int>(help_hint.size()));
    if (end + 3 < help_x) frame.text(height - 1, end + 2, message, CellStyle::Message, help_x - end - 3);
    frame.text(height - 1, help_x, help_hint, CellStyle::Message);
    if (prompt) {
        frame.fill(height - 1, 0, width, U' ', CellStyle::Selection);
        // Keep the editing end visible for long paths and narrow terminals.
        auto text = decode(*prompt);
        int length = 0; for (auto ch : text) length += cell_width(ch);
        if (length >= width) {
            size_t prefix = std::min(text.size(), static_cast<size_t>(std::max(0, std::min(12, width / 3))));
            size_t tail = text.size(); int used = static_cast<int>(prefix) + 1;
            while (tail > prefix && used + cell_width(text[tail - 1]) < width) used += cell_width(text[--tail]);
            text = text.substr(0, prefix) + U"…" + text.substr(tail);
        }
        int x = frame.text(height - 1, 0, text, CellStyle::Selection);
        cursor_y = height - 1; cursor_x = std::min(width - 1, x);
        frame.text(height - 1, x, after_cursor, CellStyle::Selection);
    }
    if (completion && height >= 5 && width >= 12) {
        int rows = std::min(std::min(12, height - 4), std::max(1, static_cast<int>(std::min(size_t(12), completion->entries.size()))));
        completion->keep_visible(static_cast<size_t>(rows));
        int box_width = std::min(88, width), left = (width - box_width) / 2;
        int bottom = height - 2, top = bottom - rows - 2;
        for (int y = top; y <= bottom; ++y) {
            frame.fill(y, left, box_width, U' ', CellStyle::Text);
            frame.put(y, left, U'║', CellStyle::Border); frame.put(y, left + box_width - 1, U'║', CellStyle::Border);
        }
        frame.fill(top, left, box_width, U'═', CellStyle::Border);
        frame.put(top, left, U'╔', CellStyle::Border); frame.put(top, left + box_width - 1, U'╗', CellStyle::Border);
        auto title = " Files: " + std::to_string(completion->entries.empty() ? 0 : completion->selected + 1) +
                     "/" + std::to_string(completion->entries.size()) + " ";
        frame.text(top, left + 2, title, CellStyle::Border, box_width - 4);
        for (int i = 0; i < rows; ++i) {
            size_t index = completion->top + static_cast<size_t>(i);
            int y = top + 1 + i;
            if (index < completion->entries.size()) {
                auto style = index == completion->selected ? CellStyle::Selection : CellStyle::Text;
                frame.fill(y, left + 1, box_width - 2, U' ', style);
                frame.text(y, left + 1, (index == completion->selected ? " > " : "   ") + completion->entries[index].name, style, box_width - 2);
            } else if (i == 0) {
                frame.text(y, left + 2, completion->error.empty() ? "No matching files" : completion->error, CellStyle::Message, box_width - 4);
            }
        }
        frame.fill(bottom - 1, left + 1, box_width - 2, U' ', CellStyle::Status);
        frame.text(bottom - 1, left + 1, completion->entries.empty() ? " Enter: use typed name   Esc: back" : " Up/Down: select   Enter: open   Tab: next   Esc: back", CellStyle::Status, box_width - 2);
        frame.fill(bottom, left, box_width, U'═', CellStyle::Border);
        frame.put(bottom, left, U'╚', CellStyle::Border); frame.put(bottom, left + box_width - 1, U'╝', CellStyle::Border);
    } else if (completion && height > 1) {
        // A compact fallback keeps the active choice visible after a tiny resize.
        frame.fill(height - 2, 0, width, U' ', CellStyle::Text);
        frame.text(height - 2, 0, completion->entries.empty() ? "No matches" : "> " + completion->entries[completion->selected].name, CellStyle::Selection);
    }
    present(std::move(frame), cursor_y, cursor_x);
 }
 enum class PromptMode { Plain, File, Search };
 std::optional<std::string> prompt(const std::string& label, const std::string& initial = "", PromptMode mode = PromptMode::Plain,
                                   const std::function<std::string(const Text&)>& preview = {}) {
    Text input = decode(initial);
    size_t caret = input.size();
    bool replace_initial = mode == PromptMode::Search && !input.empty();
    FileCompletion completion;
    bool listing = false;
    std::string feedback;
    while (!stopping) {
        draw(label + encode(input.substr(0, caret)) + feedback, listing ? &completion : nullptr,
             input.substr(caret));
        auto e = term.read_key(option);
        if (e.key == Eof) { stopping = 1; return {}; }
        if (e.key == brie::Escape) {
            if (listing) { listing = false; continue; }
            return {};
        }
        if (mode == PromptMode::File && e.key == Tab) {
            if (listing) completion.next();
            else { completion.update(encode(input)); listing = true; }
            continue;
        }
        if (listing && (e.key == Up || e.key == Down || e.key == PageUp || e.key == PageDown || e.key == Home || e.key == End)) {
            if (e.key == Home) completion.selected = 0;
            else if (e.key == End) completion.selected = completion.entries.empty() ? 0 : completion.entries.size() - 1;
            else {
                int step = e.key == PageUp || e.key == PageDown ? std::max(1, std::min(12, height - 4)) : 1;
                completion.move(e.key == Up || e.key == PageUp ? -step : step);
            }
            continue;
        }
        if (e.key == Enter) {
            if (listing && !completion.entries.empty()) {
                auto choice = completion.entries[completion.selected];
                if (!choice.directory) return choice.path;
                input = decode(choice.path); caret = input.size(); completion.update(choice.path);
                continue;
            }
            return encode(input);
        }
        if (mode == PromptMode::Search && (e.key == Left || e.key == Right)) {
            replace_initial = false;
            if (e.key == Left && caret) --caret;
            if (e.key == Right && caret < input.size()) ++caret;
            continue;
        }
        bool changed = false;
        if (e.key == Backspace && caret) {
            input.erase(--caret, 1);
            changed = true;
        } else if (mode == PromptMode::Search && e.key == Delete && caret < input.size()) {
            input.erase(caret, 1);
            changed = true;
        } else if (e.key == Paste || (e.key == Character && !e.ctrl && !e.alt && e.ch >= 32)) {
            Text added;
            if (e.key == Character) added += e.ch;
            else for (auto c : e.paste) if (c >= 32) added += c;
            if (!added.empty()) {
                if (replace_initial) { input.clear(); caret = 0; }
                input.insert(caret, added);
                caret += added.size();
                changed = true;
            }
        }
        if (changed) replace_initial = false;
        if (changed && listing) completion.update(encode(input));
        if (changed && preview) feedback = preview(input);
    }
    return {};
 }
 bool confirm(const std::string& q) {auto s=prompt(q+" [y/N] ");return s&&(*s=="y"||*s=="Y");}
 bool save(Buffer& buffer, bool as=false) {
    auto name = buffer.path;
    if (as || name.empty()) {
        auto path = prompt("Write file: ", name);
        if (!path || path->empty()) return false;
        name = *path;
        if (name != buffer.path && std::filesystem::exists(file_path(name)) && !confirm("Overwrite "+name+"?")) return false;
    }
    buffer.save(name, operation("Saving"));
    message = "Wrote " + name;
    return true;
 }
 void open() {auto s=prompt("Edit file: ","",PromptMode::File);if(!s||s->empty())return;*s=expand_home(*s);for(size_t i=0;i<buffers.size();++i)if(buffers[i].path==*s){views[active]={i};return;}buffers.push_back(Buffer::load(*s,page_threshold,operation("Indexing")));views[active]={buffers.size()-1};message="Editing "+*s;}
 size_t neighboring_window(int key, bool wrap = true) {
    dimensions();
    auto rect = panes.rectangles(width, height - 1)[active];
    auto& view = views[active];
    auto cursor = b().cursor;
    bool across = key == Left || key == Right;
    int offset = 0;
    if (across) {
        auto rows = cursor.row > view.top ? cursor.row - view.top : 0;
        offset = static_cast<int>(std::min(rows, static_cast<size_t>(std::max(0, rect.height - 3))));
    } else {
        auto columns = cursor.col > view.left ? cursor.col - view.left : 0;
        auto prefix = b().line(cursor.row, view.left, std::min(columns, static_cast<size_t>(std::max(0, rect.width - 2))));
        for (auto ch : prefix) offset += cell_width(ch, offset);
        auto end = std::max(view.left, b().line_length(cursor.row));
        if (cursor.col > end) offset += static_cast<int>(std::min(cursor.col - end, static_cast<size_t>(std::max(0, rect.width))));
        offset = std::min(offset, std::max(0, rect.width - 3));
    }
    int focus = (across ? rect.top : rect.left) + 1 + offset;
    return panes.neighbor(active, direction(key), width, height - 1, focus, wrap);
 }
 void switch_window(int key) {
    if (views.size() < 2) { message = "Only one pane"; return; }
    active = neighboring_window(key); message.clear();
 }
 void split_window(int key) {
    dimensions();
    // Keep views and the layout in sync if allocation or size validation fails.
    views.push_back(views[active]);
    try {
        if (!panes.split(active, direction(key), width, height - 1)) {
            views.pop_back(); message = "Pane too small to split"; return;
        }
    } catch (...) { views.pop_back(); throw; }
    active = views.size() - 1; zoom = false; message.clear();
 }
 void close_window(int key) {
    if (views.size() < 2) { message = "Only one pane"; return; }
    auto removed = neighboring_window(key, false);
    if (removed == active) { message = "No pane that way"; return; }
    panes.close(removed);
    views.erase(views.begin() + static_cast<ptrdiff_t>(removed));
    if (removed < active) --active;
    message.clear();
 }
 void cycle_buffer(bool previous = false) {
    if (buffers.size() < 2) return;
    auto current = views[active].buffer;
    auto target = previous ? (current + buffers.size() - 1) % buffers.size() : (current + 1) % buffers.size();
    views[active] = {target};
    message = "Editing " + (b().path.empty() ? std::string("[untitled]") : b().path);
 }
 void list() {std::string names;for(size_t i=0;i<buffers.size();++i)names+=std::to_string(i+1)+":"+(buffers[i].path.empty()?"untitled":buffers[i].path)+(buffers[i].dirty()?"*":"")+"  ";message=names;auto s=prompt("Buffer number (see below): ");if(s&&!s->empty()){size_t n=std::stoul(*s);if(n&&n<=buffers.size())views[active]={n-1};}}
 void quit() {
    auto count = std::count_if(buffers.begin(), buffers.end(), [](const Buffer& buf) { return buf.dirty(); });
    if (!count) { running = false; return; }
    auto question = "exit with " + std::to_string(count) + " saved buffers modified? (Y/N/W)";
    while (!stopping) {
        draw(question);
        auto e = term.read_key(option);
        if (e.key == Eof) { stopping = 1; return; }
        if (e.key == brie::Escape) return;
        if (e.key != Character || e.ctrl || e.alt) continue;
        if (e.ch == U'n' || e.ch == U'N') return;
        if (e.ch == U'w' || e.ch == U'W') {
            for (auto& buf : buffers) if (buf.dirty() && !save(buf)) return;
        } else if (e.ch != U'y' && e.ch != U'Y') continue;
        running = false;
        return;
    }
 }
 void help() {const std::vector<std::string> lines={
 "BRIE  -  Brief bindings for the terminal", "", "Alt+E Open   Alt+W Save   Alt+O Save as   Alt+X Exit", "Open prompt: Tab lists matches; Up/Down select; Enter opens.", "Directories end in /; Enter browses; Esc closes the list first.", "Alt+B Buffers   F3, then Arrow: split   F4, then Arrow: close neighbor", "Split Left/Right: side by side; Up/Down: above/below. Alt+F2 Zoom", "F4 keeps this pane focused; no neighbor means nothing is closed.", "Exit prompt: Y Discard   N Cancel   W Write all and exit", "Alt+N Next buffer   Alt+- Previous buffer (wrap around)", "F1, then Arrow: switch pane   Alt+Arrows: switch pane", "Alt+Z Shell   F12 Help", "", "Alt+A Exclusive mark   Alt+M Inclusive mark", "Alt+L Line mark   Alt+C Column mark   Alt+H Word mark", "Arrows move past line ends; typing there pads with spaces.", "Typing inserts at cursor and keeps the mark; it does not replace it.", "Esc Clear mark   Shift+Arrows Extend exclusive mark", "Ctrl+C Copy   Ctrl+X Cut   Ctrl+V / Insert Paste", "Keypad + Copy   Keypad - Cut   Keypad * Undo (application mode)", "No mark: copy/cut the whole current line", "Alt+U / Ctrl+Z Undo   Ctrl+Y Redo   Alt+I Insert/overwrite", "Alt+D Delete line   Alt+K Delete to end of line", "", "Home (Mac: Fn+Left): line start, pane top, file start", "End (Mac: Fn+Right): line end, pane bottom, file end", "Mac: Fn+Up = PageUp; Fn+Down = PageDown (Fn / Globe key)", "Ctrl+Left/Right Word   Ctrl+Home/End Pane top/bottom", "Ctrl+PageUp/PageDown File start/end", "Alt+G Go to line   Alt+0..9 Set bookmark   Alt+J Jump", "Alt+S / F5 Search   Shift+F5 Repeat   Alt+F5 / Ctrl+Shift+F5 Reverse", "Ctrl+F5 Toggle case   Ctrl+F6 Toggle regex   Ctrl+S Incremental search", "F5: type to replace the previous search, or use arrows to edit", "F6 Replace all (literal)", "Alt+T Replace current word (all exact occurrences)", "", "Mac Terminal.app: run brie --setup-terminal, then restart Terminal.", "Or use Esc then a letter. --mac-option enables US symbol fallback.", "Mac: F1 may need Fn+F1; F12 help may need Fn+F12.", "Scrap is internal to Brie; terminal Cmd+C/V remain terminal features.", "", "Large files page automatically above 16 MiB; Esc cancels long I/O.", "Press Esc, F12 or Enter to return. Up/Down scroll help."};
    size_t top = 0;
    while (!stopping) {
        dimensions(); Frame frame(width, height);
        for (int i = 0; i < height - 1; ++i)
            if (top + static_cast<size_t>(i) < lines.size()) frame.text(i, 0, lines[top + static_cast<size_t>(i)]);
        frame.fill(height - 1, 0, width, U' ', CellStyle::Status);
        frame.text(height - 1, 0, " Help | Up/Down scroll | F12 / Esc / Enter return", CellStyle::Status);
        present(std::move(frame), 0, 0, false);
        auto e = term.read_key(option);
        if (e.key == brie::Escape || e.key == F12 || e.key == Enter) break;
        if (e.key == Eof) { stopping = 1; break; }
        if (e.key == Down && top + 1 < lines.size()) ++top;
        if (e.key == Up && top) --top;
    }
 }
 void search(bool reverse, bool ask) {
    if (ask || needle.empty()) {
        auto input = prompt(reverse ? "Search backward: " : "Search: ", encode(needle), PromptMode::Search);
        if (!input || input->empty()) return;
        needle = decode(*input);
    }
    auto found = b().search(needle, reverse, operation("Searching"), search_options, ask && !reverse);
    message = (found ? "Found: " : "Not found: ") + encode(needle);
 }
 void incremental_search() {
    auto cursor = b().cursor;
    auto view = views[active];
    auto origin = b().offset(cursor);
    std::optional<size_t> match;
    auto restore = [&] { b().cursor = cursor; views[active] = view; };
    auto preview = [&](const Text& input) -> std::string {
        match.reset();
        restore();
        if (input.empty()) return {};
        try {
            match = b().find_search(input, origin, false, true, search_options, operation("Searching"));
        } catch (const std::regex_error&) {
            return "  [Invalid regex]";
        }
        if (!match) return "  [No match]";
        b().cursor = b().position(*match);
        return {};
    };
    try {
        auto input = prompt("Incremental search: ", "", PromptMode::Plain, preview);
        if (!input) { restore(); return; }
        if (!input->empty()) {
            needle = decode(*input);
            if (match) b().clear_mark();
            message = (match ? "Found: " : "Not found: ") + *input;
        }
    } catch (...) {
        restore();
        throw;
    }
 }
 void replace(bool word) {Text target=needle;if(word){b().word_mark();if(b().mark==Mark::None){message="Place cursor on a word";return;}target=b().copy().text;}else {auto s=prompt("Replace text: ",encode(target));if(!s||s->empty())return;target=decode(*s);}auto repl=prompt("Replace with: ");if(!repl)return;if(!confirm("Replace all occurrences of "+encode(target)+"?"))return;message="Replaced "+std::to_string(b().replace_all(target,decode(*repl),operation("Replacing")))+" occurrences";needle=target;}
 void shell() {
    term.suspend();
#ifdef _WIN32
    auto command = windows_env(L"COMSPEC");
    if (command.empty()) command = L"cmd.exe";
    bool started = _wspawnlp(_P_WAIT, command.c_str(), command.c_str(), static_cast<wchar_t*>(nullptr)) != -1;
#else
    pid_t pid = fork();
    if (pid == 0) {
        const char* command = getenv("SHELL");
        if (!command) command = "/bin/sh";
        execl(command, command, static_cast<char*>(nullptr));
        _exit(127);
    }
    if (pid > 0) { int status; while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {} }
    bool started = pid >= 0;
#endif
    term.resume();
    screen.invalidate();
    message = started ? "Returned from shell" : "Cannot start shell";
 }
 void move(Event e) {
    auto& buf = b(); auto& p = buf.cursor;
    buf.reset_typing();
    if (e.shift && buf.mark == Mark::None) buf.toggle(Mark::Exclusive);
    int h = pane_height(); auto& v = views[active];
    if ((e.ctrl && e.key == PageUp) || (e.key == Home && repeat >= 3)) p = {0, 0};
    else if ((e.ctrl && e.key == PageDown) || (e.key == End && repeat >= 3)) {
        p.row = buf.line_count() - 1;
        p.col = buf.line_length(p.row);
    } else if (e.key == Home) {
        if (e.ctrl || repeat == 2) p.row = v.top;
        p.col = 0;
    } else if (e.key == End) {
        if (e.ctrl || repeat == 2) p.row = std::min(buf.line_count() - 1, v.top + static_cast<size_t>(h) - 1);
        p.col = buf.line_length(p.row);
    } else if (e.key == Up) { if (p.row) --p.row; }
    else if (e.key == Down) { if (p.row + 1 < buf.line_count()) ++p.row; }
    else if (e.key == PageUp) p.row = p.row > static_cast<size_t>(h) ? p.row - static_cast<size_t>(h) : 0;
    else if (e.key == PageDown) p.row = std::min(buf.line_count() - 1, p.row + static_cast<size_t>(h));
    else buf.horizontal(e.key == Right, e.ctrl);
    buf.clamp_row();
 }
 void dispatch(Event e) {
 if(e.key==None)return;
 repeat = !e.ctrl && e.key == last && (e.key == Home || e.key == End) ? repeat + 1 : 1;
 last = e.ctrl ? None : e.key;
 if(e.key==Eof){running=false;return;}
 if(window_command!=WindowCommand::None){
  auto command=window_command;
  window_command=WindowCommand::None;message.clear();
  if(e.key>=Up&&e.key<=Right){
   if(command==WindowCommand::Split)split_window(e.key);
   else if(command==WindowCommand::Close)close_window(e.key);
   else switch_window(e.key);
   return;
  }
  int cancel=command==WindowCommand::Split?F3:command==WindowCommand::Close?F4:F1;
  if(e.key==brie::Escape||e.key==cancel)return;
  // Unrelated keys cancel the prefix, then run normally.
 }
 if(e.key==F1){window_command=WindowCommand::Switch;message="Window: arrows / Esc";return;}
 if(e.key==F3){window_command=WindowCommand::Split;message="Split: arrows / Esc";return;}
 if(e.key==F4){window_command=WindowCommand::Close;message="Close: arrows / Esc";return;}
 if(e.key==Paste){b().insert(e.paste);return;}
 if(e.key==brie::Escape){b().clear_mark();message="Mark cleared";return;}
 if(e.key==KeypadCopy){scrap=b().copy();b().clear_mark();message="Copied to scrap";return;}
 if(e.key==KeypadCut){b().cut(scrap);return;}
 if(e.key==KeypadUndo){b().undo();return;}
 if(e.key==F12){help();return;}
 if(e.key==F2&&e.alt){zoom=!zoom;return;}
 if(e.key==F5) {
    if(e.alt || (e.ctrl && e.shift)) search(true, true);
    else if(e.ctrl) {
        search_options.case_sensitive = !search_options.case_sensitive;
        message = search_options.case_sensitive ? "Case-sensitive search" : "Case-insensitive search";
    } else search(false, !e.shift);
    return;
 }
 if(e.key==F6) {
    if(e.ctrl && !e.alt && !e.shift) {
        search_options.regex = !search_options.regex;
        message = search_options.regex ? "Regular expression search" : "Literal search";
    } else replace(false);
    return;
 }
 if(e.alt&&e.key>=Up&&e.key<=Right){switch_window(e.key);return;}
 if(e.key==Character&&(e.alt||e.ctrl)) {char32_t c=e.ch;if(c>=U'A'&&c<=U'Z')c+=32;
 if(e.ctrl) {switch(c){case U'c':scrap=b().copy();b().clear_mark();message="Copied to scrap";return;case U'x':b().cut(scrap);message="Cut to scrap";return;case U'v':b().paste(scrap);return;case U'z':b().undo();return;case U'y':b().undo(true);return;case U's':incremental_search();return;case U'q':quit();return;default:return;}}
 if(c>=U'0'&&c<=U'9'){b().bookmarks[c-U'0']=b().cursor;message="Bookmark set";return;}
 switch(c){case U'a':b().toggle(Mark::Exclusive);break;case U'm':b().toggle(Mark::Inclusive);break;case U'l':b().toggle(Mark::Line);break;case U'c':b().toggle(Mark::Column);break;case U'h':b().word_mark();break;
 case U'd':b().delete_line();break;case U'k':b().delete_to_end();break;
 case U'i':insert=!insert;break;case U'u':b().undo();break;case U'e':open();break;case U'w':save(b());break;case U'o':save(b(),true);break;case U'x':quit();break;case U'b':list();break;case U'n':cycle_buffer();break;case U'-':cycle_buffer(true);break;case U'z':shell();break;case U's':search(false,true);break;case U't':replace(true);break;
 case U'g':{auto s=prompt("Go to line: ");if(s&&!s->empty()){size_t n=std::stoul(*s);b().reset_typing();b().cursor={n?std::min(n-1,b().line_count()-1):0,0};}break;}
 case U'j':{auto s=prompt("Jump to bookmark (0-9): ");if(s&&s->size()==1&&(*s)[0]>='0'&&(*s)[0]<='9'){auto p=b().bookmarks[static_cast<size_t>((*s)[0]-'0')];if(p){b().reset_typing();b().cursor=*p;b().clamp_row();}else message="Bookmark is not set";}break;}
 default:message="Unbound Alt key; F12 for help";break;}return;
 }
 if(e.key>=Up&&e.key<=PageDown&&e.key!=Insert&&e.key!=Delete){move(e);return;}
 switch(e.key){case Character:if(e.ch>=32&&e.ch!=127)b().insert(Text(1,e.ch),!insert);break;case Enter:b().insert(U"\n");break;case Tab:b().insert(U"\t",!insert);break;case Backspace:b().erase(true);break;case Delete:b().erase(false);break;case Insert:b().paste(scrap);break;default:break;}
 }
 public:
 App(const std::vector<std::string>& files, bool opt, size_t threshold)
     : option(opt), page_threshold(threshold) {
    for (const auto& file : files)
        buffers.push_back(Buffer::load(file, threshold, operation("Indexing")));
    if (files.empty()) {
        if (auto session = read_session(session_path())) {
            try {
                buffers.push_back(Buffer::load(session->path, threshold, operation("Indexing")));
                b().cursor = session->cursor;
                b().clamp();
            } catch (const std::exception&) { buffers.clear(); }
        }
    }
    if (buffers.empty()) buffers.emplace_back(threshold);
 }
 void run() {
    draw();
    while (running && !stopping) {
        auto e = term.read_key(option);
        if (e.key == None) {
            auto size = term.size();
            if (size.first != width || size.second != height) draw();
            continue;
        }
        try { dispatch(e); } catch (const std::exception& error) { message = error.what(); }
        if (running && !stopping) draw();
    }
    write_session(session_path(), b());
 }
};
}
#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    auto argument = [&](int i) { return utf8(argv[i]); };
#else
int main(int argc, char** argv) {
    auto argument = [&](int i) { return std::string(argv[i]); };
#endif
    setlocale(LC_ALL, "");
    try {
        // Configuration runs before constructing Terminal or entering raw mode.
        if (argc > 1 && argument(1) == "--setup-terminal") {
            if (argc > 3) throw std::runtime_error(
                "Usage: brie --setup-terminal [Terminal.app profile name]");
            return setup_terminal(argc == 3 ? std::optional<std::string>(argument(2))
                                             : std::nullopt);
        }
        std::vector<std::string> files;
        bool option = false, end = false;
        size_t threshold = PageStore::default_threshold;
        for (int i = 1; i < argc; ++i) {
            std::string arg = argument(i);
            if (!end && arg == "--") { end = true; continue; }
            if (!end && arg == "--help") {
                std::cout << "Brie - a Brief-style terminal programming editor\n"
                             "Usage: brie [--mac-option] [--paged] [--page-threshold MiB] [--] [files...]\n"
                             "       brie --setup-terminal [Terminal.app profile name]\n"
                             "F12: help. F1 then arrow: switch pane. F3 then arrow: split pane.\nF4 then arrow: close neighboring pane. Alt+X: exit. Alt+W: save. Ctrl+S: incremental search.\n"
                             "--setup-terminal enables Option as Meta for the default or named\n"
                             "macOS Terminal.app profile. Restart Terminal afterward.\n";
                return 0;
            }
            if (!end && arg == "--version") {
                std::cout << "brie 0.1.0\n";
                return 0;
            }
            if (!end && arg == "--paged") { threshold = 0; continue; }
            if (!end && arg == "--page-threshold") {
                if (++i == argc) throw std::runtime_error("--page-threshold needs a size in MiB");
                std::string value = argument(i);
                if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
                    throw std::runtime_error("Invalid page threshold");
                auto mib = std::stoull(value);
                if (mib > 1024) throw std::runtime_error("Page threshold must be 0..1024 MiB");
                threshold = static_cast<size_t>(mib) * 1024 * 1024;
                continue;
            }
            if (!end && arg == "--mac-option") { option = true; continue; }
            if (!end && arg.size() > 1 && arg[0] == '-')
                throw std::runtime_error("Unknown option: " + arg);
            files.push_back(arg);
        }
        App app(files, option, threshold);
        app.run();
    } catch (const std::exception& e) {
        std::cerr << "brie: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
