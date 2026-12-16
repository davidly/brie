#include "temp_directory.hpp"
#include "../src/terminal.hpp"
#include "../src/terminal_setup.hpp"
#include <iostream>
#include <cstdlib>
using namespace brie;
void check(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
void column_virtual_space(size_t threshold) {
 Buffer b(threshold); b.insert(U"a\n123456\n\nxy"); b.cursor={0,1}; b.toggle(Mark::Column);
 for(int i=0;i<3;++i){b.horizontal(true,false);b.clamp_row();}
 check(b.cursor==Pos{0,4},"column right passes EOL without wrapping");
 b.cursor.row=2;b.clamp_row();check(b.cursor==Pos{2,4},"column vertical motion preserves virtual column on empty row");
 check(b.selected({0,4})&&b.selected({2,2})&&!b.selected({2,5}),"virtual rectangle geometry");
 auto original=b.text();auto scrap=b.copy();
 check(scrap.kind==Mark::Column&&scrap.text==U"    \n2345\n    ","copy pads virtual rectangle with spaces");
 check(b.text()==original,"virtual navigation and copy do not add spaces to source");
 b.cut(scrap);check(b.text()==U"a\n16\n\nxy","virtual column cut deletes only existing characters");
 check(b.undo()&&b.text()==original,"undo virtual rectangle cut");
 check(b.mark==Mark::None&&b.cursor==Pos{2,4},"undo clears column mark and keeps virtual cursor");
 Buffer dest(threshold);dest.insert(U">\n>\n>");dest.cursor={0,1};dest.paste(scrap);
 check(dest.text()==U">    \n>2345\n>    ","paste preserves rectangle width and empty rows");
 b.cursor={0,1};b.toggle(Mark::Column);b.horizontal(true,false);b.horizontal(false,false);
 check(b.cursor==Pos{0,1},"column left returns from virtual space without changing rows");
 b.horizontal(true,false);b.delete_to_end();check(b.text()==original,"delete to end in virtual space is harmless");
 b.toggle(Mark::Column);check(b.cursor==Pos{0,2},"toggle off keeps virtual cursor");
 b.horizontal(true,false);check(b.cursor==Pos{0,3},"unmarked right enters virtual space without wrapping");
 b.cursor={0,1};b.toggle(Mark::Column);b.horizontal(true,false);b.toggle(Mark::Exclusive);
 check(b.cursor==Pos{0,2}&&b.anchor==Pos{0,2},"switching mark modes keeps virtual cursor");
}
void unmarked_virtual_space(size_t threshold) {
 const Text original=U"ab\n\nlonger";
 auto make=[&]{Buffer b(threshold);b.insert(original);b.cursor={0,2};for(int i=0;i<3;++i)b.horizontal(true,false);return b;};
 auto b=make();check(b.cursor==Pos{0,5}&&b.text()==original,"right moves past end of line without changing text");
 b.cursor.row=1;b.clamp_row();check(b.cursor==Pos{1,5},"vertical motion keeps virtual column on empty row");
 b.cursor={2,0};b.horizontal(false,false);check(b.cursor==Pos{2,0},"left at column zero does not wrap");
 b=make();b.erase(true);check(b.cursor==Pos{0,4}&&b.text()==original,"backspace in virtual space only moves left");
 b.insert(U"x");check(b.text()==U"ab  x\n\nlonger"&&b.cursor==Pos{0,5},"typing in virtual space pads with spaces");
 check(b.undo()&&b.text()==original,"undo removes padding with typed text");
 b=make();b.insert(U"x",true);check(b.text()==U"ab   x\n\nlonger","overwrite in virtual space pads with spaces");
 b=make();b.insert(U"\n");check(b.text()==U"ab\n\n\nlonger"&&b.cursor==Pos{1,0},"enter in virtual space adds no trailing spaces");
 b=make();b.paste({U"zz",Mark::Exclusive});check(b.text()==U"ab   zz\n\nlonger","scrap paste in virtual space pads with spaces");
 b=make();b.erase(false);check(b.text()==U"ab   \nlonger"&&b.cursor==Pos{0,5},"delete in virtual space pads and joins at cursor");
 check(b.undo()&&b.text()==original,"undo padded join");
 b=make();b.cursor.row=2;b.cursor.col=9;b.erase(false);check(b.text()==original&&b.cursor==Pos{2,9},"delete in virtual space on last line does nothing");
 b=make();b.horizontal(false,true);check(b.cursor==Pos{0,0}&&b.text()==original,"word left from virtual space");
 b=make();b.toggle(Mark::Exclusive);b.toggle(Mark::Exclusive);check(b.cursor==Pos{0,5},"clearing a mark keeps virtual cursor");
 b=make();b.clamp();check(b.cursor==Pos{0,2},"clamp still limits restored positions to the text");
}
void typing_under_mark(size_t threshold) {
 auto make = [&](const Text& text=U"abcdef\n123456") { Buffer b(threshold); b.insert(text); return b; };
 auto b=make();b.cursor={0,1};b.toggle(Mark::Exclusive);b.cursor={0,4};b.insert(U"x");
 check(b.text()==U"abcdxef\n123456"&&b.cursor==Pos{0,5},"typing inserts at cursor without deleting forward selection");
 check(b.mark==Mark::Exclusive&&b.anchor==Pos{0,1}&&b.copy().text==U"bcdx","forward mark includes typed character");
 check(b.undo()&&b.text()==U"abcdef\n123456","undo marked typing");
 check(b.undo(true)&&b.text()==U"abcdxef\n123456","redo marked typing");
 b=make();b.cursor={0,4};b.toggle(Mark::Exclusive);b.cursor={0,1};b.insert(U"x");b.insert(U"y");
 check(b.text()==U"axybcdef\n123456"&&b.anchor==Pos{0,6}&&b.cursor==Pos{0,3},"reverse mark rebases anchor after repeated typing");
 check(b.copy().text==U"xybcd"&&b.selected({0,1})&&b.selected({0,2}),"reverse exclusive mark retains all inserted text");
 b.horizontal(true,false);check(!b.selected({0,1}),"navigation resumes anchor/cursor marking");
 b=make();b.cursor={0,1};b.toggle(Mark::Inclusive);b.cursor={0,3};b.insert(U"x");
 check(b.text()==U"abcxdef\n123456"&&b.copy().text==U"bcxd","inclusive forward mark preserves original endpoint character");
 b=make();b.cursor={0,4};b.toggle(Mark::Inclusive);b.cursor={0,1};b.insert(U"x");
 check(b.copy().text==U"xbcde"&&b.selected({0,1}),"inclusive reverse mark includes inserted character");
 b=make();b.cursor={0,2};b.toggle(Mark::Exclusive);b.insert(U"x");
 check(b.copy().text==U"x","typing into zero-width mark selects inserted text");
 b=make(U"ab\ncd\nef");b.cursor={2,1};b.toggle(Mark::Exclusive);b.cursor={0,1};b.insert(U"日\n");
 check(b.text()==U"a日\nb\ncd\nef"&&b.cursor==Pos{1,0}&&b.anchor==Pos{3,1},"newline and Unicode insertion rebases a later anchor");
 check(b.copy().text==U"日\nb\ncd\ne","reverse multi-line mark retains inserted newline and text");
 b=make();b.cursor={0,1};b.toggle(Mark::Line);b.cursor={1,1};b.insert(U"x");
 check(b.mark==Mark::Line&&b.copy().text==U"abcdef\n1x23456\n","line mark remains after typing");
 b=make(U"ab\ncd\nef");b.cursor={2,1};b.toggle(Mark::Line);b.cursor={0,1};b.insert(U"X\n");
 check(b.copy().text==U"aX\nb\ncd\nef\n","reverse line mark includes split line");
 b=make();b.cursor={0,1};b.toggle(Mark::Column);b.cursor={1,3};b.insert(U"x");
 check(b.text()==U"abcdef\n123x456"&&b.mark==Mark::Column&&b.selected({1,3}),"typing in column mark inserts only at cursor");
 b=make();b.cursor={1,4};b.toggle(Mark::Column);b.cursor={0,1};b.insert(U"x");b.insert(U"y");
 check(b.text()==U"axybcdef\n123456"&&b.selected({0,1})&&b.selected({0,2}),"reverse column typing includes inserted characters");
 b=make(U"abc\nx");b.cursor={0,0};b.toggle(Mark::Column);b.cursor={1,4};b.insert(U"z");
 check(b.text()==U"abc\nx   z"&&b.cursor==Pos{1,5}&&b.selected({1,4}),"virtual column typing pads only cursor line");
 check(b.undo()&&b.text()==U"abc\nx","undo virtual-space padding and typing as one edit");
 b=make();b.cursor={0,1};b.toggle(Mark::Exclusive);b.cursor={0,4};b.insert(U"x",true);
 check(b.text()==U"abcdxf\n123456"&&b.copy().text==U"bcdx","overwrite under mark affects only cursor character");
 b=make();b.cursor={0,1};b.toggle(Mark::Exclusive);b.cursor={0,4};b.insert(U"\t");
 check(b.text()==U"abcd\tef\n123456"&&b.copy().text==U"bcd\t","Tab retains selection");
 b=make();b.cursor={0,1};b.toggle(Mark::Exclusive);b.cursor={0,4};b.paste({U"x",Mark::Exclusive});
 check(b.text()==U"axef\n123456"&&b.mark==Mark::None,"explicit scrap paste retains replacement semantics");
}
int main(){try{
 column_virtual_space(PageStore::default_threshold);column_virtual_space(0);
 unmarked_virtual_space(PageStore::default_threshold);unmarked_virtual_space(0);
 typing_under_mark(PageStore::default_threshold);typing_under_mark(0);
 Buffer b;b.insert(U"hello\nworld\n");check(b.line_count()==3,"split lines");check(b.undo(),"undo");check(b.text().empty(),"undo content");check(b.undo(true),"redo");
 b.cursor={0,1};b.toggle(Mark::Exclusive);b.cursor={0,4};check(b.copy().text==U"ell","exclusive mark");b.mark=Mark::None;b.toggle(Mark::Inclusive);b.cursor={0,1};check(b.copy().text==U"ello","inclusive reverse");
 Scrap s;b.cut(s);check(b.line(0)==U"h","cut selection");b.paste(s);check(b.line(0)==U"hello","paste selection");
 b.mark=Mark::None;b.cursor={0,1};b.toggle(Mark::Column);b.cursor={1,2};check(b.copy().text==U"el\nor","column copy");b.cut(s);check(b.line(0)==U"hlo"&&b.line(1)==U"wld","column cut");b.paste(s);check(b.line(0)==U"hello"&&b.line(1)==U"world","column paste");
 b.mark=Mark::None;b.cursor={1,2};s=b.copy();check(s.kind==Mark::Line&&s.text==U"world\n","unmarked line copy");b.cut(s);check(b.line(1).empty(),"line cut");b.paste(s);check(b.line(1)==U"world","line paste");
 b.mark=Mark::None;b.cursor={0,0};check(b.search(U"world"),"search");check(b.cursor.row==1,"search location");check(b.search(U"hello",true),"reverse search");check(b.replace_all(U"o",U"OO")==2,"replace count");
 Buffer unicode;unicode.insert(decode("café 日本\n"));check(encode(unicode.text())=="café 日本\n","unicode roundtrip");unicode.cursor={0,4};unicode.erase(true);check(unicode.line(0)==U"caf 日本","unicode erase");
 Buffer searching(0);searching.assign(U"alpha\nALPHA\n"+Text(320,U'x')+U" needle42\n");
 check(searching.search(U"alpha",false,{}, {}, true)&&searching.cursor==Pos{0,0},"search includes cursor");
 check(searching.search(U"alpha",false,{}, {false,false})&&searching.cursor==Pos{1,0},"case-insensitive next");
 check(searching.search(U"needle[0-9]+",false,{}, {true,true})&&searching.cursor==Pos{2,321},"regex past visible line slice");
 check(searching.search(U"^alpha",true,{}, {false,true})&&searching.cursor==Pos{1,0},"backward regex");
 auto dir=test_directory();auto file=utf8_path(dir/"test.txt");unicode.crlf=true;unicode.save(file);check(!unicode.dirty(),"save revision");auto loaded=Buffer::load(file);check(loaded.text()==unicode.text()&&loaded.crlf,"CRLF roundtrip");unicode.insert(U"x");check(unicode.dirty(),"modified");unicode.undo();check(!unicode.dirty(),"undo to saved");unicode.undo(true);check(unicode.dirty(),"redo from saved");std::filesystem::remove_all(dir);
 check(sequence("1;3A").key==Up&&sequence("1;3A").alt,"modified arrow");check(sequence("109;3u").ch==U'm'&&sequence("109;3u").alt,"kitty alt");check(sequence("57350;5u").key==Left&&sequence("57350;5u").ctrl,"kitty functional");check(sequence("17~").key==F6,"function key");check(sequence("200~").key==Paste,"bracketed paste");
 check(sequence("15;2~").key==F5&&sequence("15;2~").shift,"xterm Shift+F5");
 check(sequence("57368;2u").key==F5&&sequence("57368;2u").shift,"kitty Shift+F5");
 check(sequence("25~").key==F5&&sequence("25~").shift,"captured Terminal.app Shift+F5");
 check(sequence("31~").key==F5&&sequence("31~").shift,"Terminal.app legacy Shift+F5");
 check(sequence("31;5~").key==F5&&sequence("31;5~").ctrl&&sequence("31;5~").shift,"legacy Shift+F5 retains modifiers");
 check(sequence("k").key==KeypadCopy&&sequence("m").key==KeypadCut&&sequence("j").key==KeypadUndo,"application keypad operators");
 check(sequence("57413u").key==KeypadCopy&&sequence("57411u").key==KeypadUndo,"kitty keypad operators");
 check(sequence("57417u").key==Left&&sequence("57418u").key==Right&&sequence("57419u").key==Up&&sequence("57420u").key==Down,"kitty keypad arrows");
 check(sequence("57421u").key==PageUp&&sequence("57422u").key==PageDown&&sequence("57423u").key==Home&&sequence("57424u").key==End,"kitty keypad paging");
 check(sequence("57425u").key==Insert&&sequence("57426u").key==Delete,"kitty keypad insert/delete");
 check(sequence("57417;5:2u").key==Left&&sequence("57417;5:2u").ctrl&&sequence("57417;5:3u").key==None,"kitty keypad modified repeat and release");
 check(sequence("p").ch==U'0'&&sequence("M").key==Enter,"application keypad text");
 bool rejected=false;try{decode(std::string("\xc0\xaf",2));}catch(...){rejected=true;}check(rejected,"reject overlong UTF-8");
 Buffer edge;edge.insert(U"abc");edge.cursor={0,3};edge.erase(false);check(edge.text()==U"abc","EOF delete");edge.cursor={0,0};edge.erase(true);check(edge.text()==U"abc","BOF backspace");edge.mark=Mark::Line;edge.anchor=edge.cursor;edge.erase(false);check(edge.line_count()==1&&edge.text().empty(),"whole buffer selection deletion");
#ifdef __APPLE__
 CFRef<CFMutableDictionaryRef> profiles(CFDictionaryCreateMutable(kCFAllocatorDefault,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks));
 CFRef<CFMutableDictionaryRef> profile(CFDictionaryCreateMutable(kCFAllocatorDefault,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks));
 CFDictionarySetValue(profile.get(),CFSTR("useOptionAsMetaKey"),kCFBooleanFalse);
 CFDictionarySetValue(profile.get(),CFSTR("name"),CFSTR("Work's: 日本"));
 CFDictionarySetValue(profile.get(),CFSTR("Other preference"),kCFBooleanTrue);
 CFDictionarySetValue(profiles.get(),CFSTR("Work's: 日本"),profile.get());
 CFDictionarySetValue(profiles.get(),CFSTR("Other profile"),profile.get());
 CFRef<CFMutableDictionaryRef> updated(profiles_with_meta(profiles.get(),CFSTR("Work's: 日本")));
 auto changed=static_cast<CFDictionaryRef>(CFDictionaryGetValue(updated.get(),CFSTR("Work's: 日本")));
 check(CFEqual(CFDictionaryGetValue(changed,CFSTR("useOptionAsMetaKey")),kCFBooleanTrue),"enable Meta");
 check(CFEqual(CFDictionaryGetValue(changed,CFSTR("Other preference")),kCFBooleanTrue),"preserve unrelated preferences");
 check(CFEqual(CFDictionaryGetValue(profile.get(),CFSTR("useOptionAsMetaKey")),kCFBooleanFalse),"do not mutate original profile");
 check(CFEqual(CFDictionaryGetValue(updated.get(),CFSTR("Other profile")),profile.get()),"preserve other profiles");
 check(cf_text(CFSTR("Work's: 日本"))=="Work's: 日本","unicode profile name");
 CFRef<CFStringRef> roundtrip(cf_string("Work's: 日本"));check(CFEqual(roundtrip.get(),CFSTR("Work's: 日本")),"encode profile name");
 CFRef<CFMutableDictionaryRef> again(profiles_with_meta(updated.get(),CFSTR("Work's: 日本")));
 check(CFEqual(again.get(),updated.get()),"idempotent setup");
 rejected=false;try{CFRef<CFMutableDictionaryRef> missing(profiles_with_meta(profiles.get(),CFSTR("missing")));}catch(...){rejected=true;}check(rejected,"reject unknown profile");
#endif
 std::cout<<"All editor and decoder checks passed\n";
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;} }
