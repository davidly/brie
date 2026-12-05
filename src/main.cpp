#include "terminal.hpp"
#include "screen.hpp"
#include "terminal_setup.hpp"
#include <iomanip>
#include <chrono>
#include <sys/wait.h>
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
 size_t active=0;
 bool zoom=false,insert=true,option=false,running=true;
 size_t page_threshold=PageStore::default_threshold;
 int width=80,height=24,repeat=0,last=None;
 Scrap scrap;
 Text needle;
 std::string message;
 Buffer& b(){return buffers[views[active].buffer];}
 int count()const{return zoom?1:static_cast<int>(views.size());}
 struct Pane { int top, height; };
 Pane pane(size_t index) const {
    int i = zoom ? 0 : static_cast<int>(index);
    int total = std::max(0, height - 1);
    int top = total * i / count(), bottom = total * (i + 1) / count();
    return {top, bottom - top};
 }
 int pane_height() const { return std::max(1, pane(active).height - 2); }
 void dimensions() {
    auto dim = term.size(); width = std::max(1, dim.first); height = std::max(1, dim.second);
 }
 void present(Frame frame, int y, int x, bool visible = true) {
    auto output = screen.update(std::move(frame), y, x, visible);
    if (!output.empty()) std::cout << output << std::flush;
 }
 Progress operation(const std::string& label) {
    auto last = std::make_shared<std::chrono::steady_clock::time_point>();
    return [this, label, last](size_t done, size_t total) {
        auto now = std::chrono::steady_clock::now();
        if (done < total && now - *last < std::chrono::milliseconds(100)) return;
        *last = now; term.check_cancel(option); dimensions();
        auto frame = screen.snapshot(width, height);
        frame.fill(height - 1, 0, width, U' ', CellStyle::Message);
        frame.text(height - 1, 0, " " + label + " " + std::to_string(total ? done * 100 / total : 100) + "%  (Esc cancels)", CellStyle::Message);
        present(std::move(frame), height - 1, 0, false);
    };
 }
 void draw(const std::optional<std::string>& prompt = {}) {
    dimensions();
    Frame frame(width, height);
    int cursor_y = 0, cursor_x = 0;
    int content_width = std::max(1, width - 2);
    for (size_t vi = 0; vi < views.size(); ++vi) {
        if (zoom && vi != active) continue;
        auto layout = pane(vi); if (layout.height < 2 || width < 3) continue;
        auto& v = views[vi]; auto& buf = buffers[v.buffer];
        int h = std::max(0, layout.height - 2), bottom = layout.top + layout.height - 1;
        CellStyle border = vi == active ? CellStyle::Border : CellStyle::Text;
        frame.fill(layout.top, 0, width, U'═', border);
        frame.put(layout.top, 0, U'╔', border); frame.put(layout.top, width - 1, U'╗', border);
        auto name = buf.path.empty() ? std::string("[untitled]") : std::filesystem::path(buf.path).filename().string();
        auto title = decode(" " + name + (buf.dirty() ? " *" : "") + " ");
        int title_width = 0; for (auto c : title) title_width += cell_width(c);
        frame.text(layout.top, std::max(1, (width - title_width) / 2), title, border, width - 2);
        frame.fill(bottom, 0, width, U'░', border);
        frame.put(bottom, 0, U'╚', border); frame.put(bottom, width - 1, U'╝', border);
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
            cursor_y = layout.top + 1 + static_cast<int>(buf.cursor.row - v.top); cursor_x = cx + 1;
        }
        if (width > 4) {
            frame.put(bottom, 1, U'◄', border); frame.put(bottom, width - 2, U'►', border);
            auto length = std::max(buf.line_length(buf.cursor.row), v.left + static_cast<size_t>(content_width));
            int track = width - 4;
            int thumb = std::max(1, static_cast<int>(static_cast<double>(content_width) / static_cast<double>(std::max(size_t(1), length)) * track));
            int at = static_cast<int>(static_cast<double>(v.left) / static_cast<double>(std::max(size_t(1), length)) * track);
            frame.fill(bottom, 2 + std::min(track - 1, at), std::min(thumb, track - std::min(track - 1, at)), U'▓', border);
        }
        for (int r = 0; r < h; ++r) {
            int y = layout.top + 1 + r;
            frame.put(y, 0, U'║', border);
            size_t row = v.top + static_cast<size_t>(r); int used = 0;
            if (row < buf.line_count()) {
                auto text = buf.line(row, v.left, static_cast<size_t>(content_width) * 4);
                auto syntax = colors(text); size_t rendered = 0;
                for (size_t col = 0; col < text.size(); ++col) {
                    auto ch = text[col]; int n = cell_width(ch, used);
                    if (used + n > content_width) break;
                    auto style = buf.selected({row, v.left + col}) ? CellStyle::Selection : syntax[col];
                    if (ch == U'\t') frame.fill(y, used + 1, n, U' ', style);
                    else frame.put(y, used + 1, ch, style);
                    used += n; rendered = col + 1;
                }
                if (buf.mark == Mark::Column && rendered == text.size() && v.left + text.size() >= buf.line_length(row)) {
                    auto col = std::max(v.left, buf.line_length(row));
                    while (used < content_width) {
                        frame.put(y, used + 1, U' ', buf.selected({row, col++}) ? CellStyle::Selection : CellStyle::Text); ++used;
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
            frame.put(y, width - 1, glyph, border);
        }
    }
    auto& buf = b();
    std::string mode = buf.mark == Mark::None ? "" : buf.mark == Mark::Column ? " COL" : buf.mark == Mark::Line ? " LINE" : buf.mark == Mark::Inclusive ? " MARK" : " MARK-A";
    std::string status = " BRIE  Line: " + std::to_string(buf.cursor.row + 1) + "/" + std::to_string(buf.line_count()) +
        "  Col: " + std::to_string(buf.cursor.col + 1) + "  " + (insert ? "INS" : "OVR") + mode + "  " + (buf.crlf ? "CRLF" : "LF") + (buf.document.paged() ? " PAGED" : "");
    frame.fill(height - 1, 0, width, U' ', CellStyle::Status);
    int end = frame.text(height - 1, 0, status, CellStyle::Status);
    if (end + 3 < width) frame.text(height - 1, end + 2, message.empty() ? "F1 Help" : message, CellStyle::Message);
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
    }
    present(std::move(frame), cursor_y, cursor_x);
 }
 std::optional<std::string> prompt(const std::string& label, const std::string& initial = "") {
    Text input = decode(initial);
    while (!stopping) {
        draw(label + encode(input)); auto e = term.read_key(option);
        if (e.key == Eof) { stopping = 1; return {}; }
        if (e.key == Escape) return {};
        if (e.key == Enter) return encode(input);
        if (e.key == Backspace && !input.empty()) input.pop_back();
        else if (e.key == Character && !e.ctrl && !e.alt && e.ch >= 32) input += e.ch;
        else if (e.key == Paste) for (auto c : e.paste) if (c >= 32) input += c;
    }
    return {};
 }
 bool confirm(const std::string& q) {auto s=prompt(q+" [y/N] ");return s&&(*s=="y"||*s=="Y");}
 bool save(bool as=false) {auto name=b().path;if(as||name.empty()) {auto s=prompt("Write file: ",name);if(!s||s->empty())return false;name=*s;if(name!=b().path&&std::filesystem::exists(name)&&!confirm("Overwrite "+name+"?"))return false;} b().save(name,operation("Saving"));message="Wrote "+name;return true;}
 void open() {auto s=prompt("Edit file: ");if(!s||s->empty())return;for(size_t i=0;i<buffers.size();++i)if(buffers[i].path==*s){views[active]={i};return;}buffers.push_back(Buffer::load(*s,page_threshold,operation("Indexing")));views[active]={buffers.size()-1};message="Editing "+*s;}
 void list() {std::string names;for(size_t i=0;i<buffers.size();++i)names+=std::to_string(i+1)+":"+(buffers[i].path.empty()?"untitled":buffers[i].path)+(buffers[i].dirty()?"*":"")+"  ";message=names;auto s=prompt("Buffer number (see below): ");if(s&&!s->empty()){size_t n=std::stoul(*s);if(n&&n<=buffers.size())views[active]={n-1};}}
 void quit() {for(size_t i=0;i<buffers.size();++i)if(buffers[i].dirty()) {auto s=prompt("Save "+(buffers[i].path.empty()?std::string("untitled"):buffers[i].path)+"? [y/n/c] ");if(!s||(*s!="y"&&*s!="n"))return;if(*s=="y") {views[active].buffer=i;if(!save())return;}}running=false;}
 void help() {const std::vector<std::string> lines={
 "BRIE  -  Brief bindings for the terminal", "", "Alt+E Open   Alt+W Save   Alt+O Save as   Alt+X Exit", "Alt+B Buffers   F3 Split   F4 Close pane   Alt+F2 Zoom", "Alt+Arrows Switch pane   Alt+Z Shell   F1 Help", "", "Alt+A Exclusive mark   Alt+M Inclusive mark", "Alt+L Line mark   Alt+C Column mark   Alt+H Word mark", "Column marks: arrows can move beyond line ends; blanks copy as spaces.", "Esc Clear mark   Shift+Arrows Extend exclusive mark", "Ctrl+C Copy   Ctrl+X Cut   Ctrl+V / Insert Paste", "Keypad + Copy   Keypad - Cut   Keypad * Undo (application mode)", "No mark: copy/cut the whole current line", "Alt+U / Ctrl+Z Undo   Ctrl+Y Redo   Alt+I Insert/overwrite", "Alt+D Delete line   Alt+K Delete to end of line", "", "Home (Mac: Fn+Left): line start, pane top, file start", "End (Mac: Fn+Right): line end, pane bottom, file end", "Mac: Fn+Up = PageUp; Fn+Down = PageDown (Fn / Globe key)", "Ctrl+Left/Right Word   Ctrl+Home/End File start/end", "Alt+G Go to line   Alt+0..9 Set bookmark   Alt+J Jump", "Alt+S Search   F5 Repeat   Alt+F5 Reverse   F6 Replace all", "Alt+T Replace current word (all exact occurrences)", "", "Mac Terminal.app: run brie --setup-terminal, then restart Terminal.", "Or use Esc then a letter. --mac-option enables US symbol fallback.", "Ctrl shortcuts work on compact keyboards; F1 may need Fn+F1.", "Scrap is internal to Brie; terminal Cmd+C/V remain terminal features.", "", "Large files page automatically above 16 MiB; Esc cancels long I/O.", "Press Esc, F1 or Enter to return. Up/Down scroll help."};
    size_t top = 0;
    while (!stopping) {
        dimensions(); Frame frame(width, height);
        for (int i = 0; i < height - 1; ++i)
            if (top + static_cast<size_t>(i) < lines.size()) frame.text(i, 0, lines[top + static_cast<size_t>(i)]);
        frame.fill(height - 1, 0, width, U' ', CellStyle::Status);
        frame.text(height - 1, 0, " Help | Up/Down scroll | Esc return", CellStyle::Status);
        present(std::move(frame), 0, 0, false);
        auto e = term.read_key(option);
        if (e.key == Escape || e.key == F1 || e.key == Enter) break;
        if (e.key == Eof) { stopping = 1; break; }
        if (e.key == Down && top + 1 < lines.size()) ++top;
        if (e.key == Up && top) --top;
    }
 }
 void search(bool reverse,bool ask) {if(ask||needle.empty()) {auto s=prompt(reverse?"Search backward: ":"Search: ",encode(needle));if(!s)return;needle=decode(*s);}message=b().search(needle,reverse,operation("Searching"))?"Found: "+encode(needle):"Not found: "+encode(needle);}
 void replace(bool word) {Text target=needle;if(word){b().word_mark();if(b().mark==Mark::None){message="Place cursor on a word";return;}target=b().copy().text;}else {auto s=prompt("Replace text: ",encode(target));if(!s||s->empty())return;target=decode(*s);}auto repl=prompt("Replace with: ");if(!repl)return;if(!confirm("Replace all occurrences of "+encode(target)+"?"))return;message="Replaced "+std::to_string(b().replace_all(target,decode(*repl),operation("Replacing")))+" occurrences";needle=target;}
 void shell() {term.suspend();pid_t pid=fork();if(pid==0){const char* shell=getenv("SHELL");if(!shell)shell="/bin/sh";execl(shell,shell,static_cast<char*>(nullptr));_exit(127);}if(pid>0){int status;while(waitpid(pid,&status,0)<0&&errno==EINTR){}}term.resume();screen.invalidate();message=pid<0?"Cannot start shell":"Returned from shell";}
 void move(Event e) {
    auto& buf = b(); auto& p = buf.cursor;
    if (e.shift && buf.mark == Mark::None) buf.toggle(Mark::Exclusive);
    int h = pane_height(); auto& v = views[active];
    if (e.key == Home) {
        if (e.ctrl || repeat >= 3) p = {0, 0};
        else if (repeat == 2) p = {v.top, 0}; else p.col = 0;
    } else if (e.key == End) {
        if (e.ctrl || repeat >= 3) p = {buf.line_count() - 1, buf.line_length(buf.line_count() - 1)};
        else if (repeat == 2) { p.row = std::min(buf.line_count() - 1, v.top + static_cast<size_t>(h) - 1); p.col = buf.line_length(p.row); }
        else p.col = buf.line_length(p.row);
    } else if (e.key == Up) { if (p.row) --p.row; }
    else if (e.key == Down) { if (p.row + 1 < buf.line_count()) ++p.row; }
    else if (e.key == PageUp) p.row = p.row > static_cast<size_t>(h) ? p.row - static_cast<size_t>(h) : 0;
    else if (e.key == PageDown) p.row = std::min(buf.line_count() - 1, p.row + static_cast<size_t>(h));
    else buf.horizontal(e.key == Right, e.ctrl);
    buf.clamp();
 }
 void dispatch(Event e) {
 if(e.key==None)return;
 repeat=(e.key==last&&(e.key==Home||e.key==End))?repeat+1:1;last=e.key;
 if(e.key==Eof){running=false;return;}
 if(e.key==Paste){b().insert(e.paste);return;}
 if(e.key==Escape){b().clear_mark();message="Mark cleared";return;}
 if(e.key==KeypadCopy){scrap=b().copy();b().clear_mark();message="Copied to scrap";return;}
 if(e.key==KeypadCut){b().cut(scrap);return;}
 if(e.key==KeypadUndo){b().undo();return;}
 if(e.key==F1){help();return;}
 if(e.key==F2&&e.alt){zoom=!zoom;return;}
 if(e.key==F3){if((height-1)/static_cast<int>(views.size()+1)<4){message="Terminal too short for another pane";return;}views.push_back(views[active]);active=views.size()-1;zoom=false;return;}
 if(e.key==F4){if(views.size()>1){views.erase(views.begin()+static_cast<long>(active));active=std::min(active,views.size()-1);}else message="Only one pane";return;}
 if(e.key==F5){search(e.alt,false);return;}
 if(e.key==F6){replace(false);return;}
 if(e.alt&&e.key>=Up&&e.key<=Right){active=(active+((e.key==Up||e.key==Left)?views.size()-1:1))%views.size();return;}
 if(e.key==Character&&(e.alt||e.ctrl)) {char32_t c=e.ch;if(c>=U'A'&&c<=U'Z')c+=32;
 if(e.ctrl) {switch(c){case U'c':scrap=b().copy();b().clear_mark();message="Copied to scrap";return;case U'x':b().cut(scrap);message="Cut to scrap";return;case U'v':b().paste(scrap);return;case U'z':b().undo();return;case U'y':b().undo(true);return;case U's':save();return;case U'q':quit();return;default:return;}}
 if(c>=U'0'&&c<=U'9'){b().bookmarks[c-U'0']=b().cursor;message="Bookmark set";return;}
 switch(c){case U'a':b().toggle(Mark::Exclusive);break;case U'm':b().toggle(Mark::Inclusive);break;case U'l':b().toggle(Mark::Line);break;case U'c':b().toggle(Mark::Column);break;case U'h':b().word_mark();break;
 case U'd':b().delete_line();break;case U'k':b().delete_to_end();break;
 case U'i':insert=!insert;break;case U'u':b().undo();break;case U'e':open();break;case U'w':save();break;case U'o':save(true);break;case U'x':quit();break;case U'b':list();break;case U'z':shell();break;case U's':search(false,true);break;case U't':replace(true);break;
 case U'g':{auto s=prompt("Go to line: ");if(s&&!s->empty()){size_t n=std::stoul(*s);b().cursor={n?std::min(n-1,b().line_count()-1):0,0};}break;}
 case U'j':{auto s=prompt("Jump to bookmark (0-9): ");if(s&&s->size()==1&&(*s)[0]>='0'&&(*s)[0]<='9'){auto p=b().bookmarks[static_cast<size_t>((*s)[0]-'0')];if(p){b().cursor=*p;b().clamp();}else message="Bookmark is not set";}break;}
 default:message="Unbound Alt key; F1 for help";break;}return;
 }
 if(e.key>=Up&&e.key<=PageDown&&e.key!=Insert&&e.key!=Delete){move(e);return;}
 switch(e.key){case Character:if(e.ch>=32&&e.ch!=127)b().insert(Text(1,e.ch),!insert);break;case Enter:b().insert(U"\n");break;case Tab:b().insert(U"\t",!insert);break;case Backspace:b().erase(true);break;case Delete:b().erase(false);break;case Insert:b().paste(scrap);break;default:break;}
 }
 public:
 App(const std::vector<std::string>& files,bool opt,size_t threshold):option(opt),page_threshold(threshold) {for(const auto& file:files)buffers.push_back(Buffer::load(file,threshold,operation("Indexing")));if(buffers.empty())buffers.emplace_back(threshold);}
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
 }
};
}
int main(int argc, char** argv) {
    setlocale(LC_ALL, "");
    try {
        // Configuration runs before constructing Terminal or entering raw mode.
        if (argc > 1 && std::string(argv[1]) == "--setup-terminal") {
            if (argc > 3) throw std::runtime_error(
                "Usage: brie --setup-terminal [Terminal.app profile name]");
            return setup_terminal(argc == 3 ? std::optional<std::string>(argv[2])
                                             : std::nullopt);
        }
        std::vector<std::string> files;
        bool option = false, end = false;
        size_t threshold = PageStore::default_threshold;
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (!end && arg == "--") { end = true; continue; }
            if (!end && arg == "--help") {
                std::cout << "Brie - a Brief-style terminal programming editor\n"
                             "Usage: brie [--mac-option] [--paged] [--page-threshold MiB] [--] [files...]\n"
                             "       brie --setup-terminal [Terminal.app profile name]\n"
                             "F1: key reference. Alt+X: exit. Ctrl+S: save.\n"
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
                std::string value = argv[i];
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
