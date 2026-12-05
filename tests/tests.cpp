#include "../src/terminal.hpp"
#include "../src/terminal_setup.hpp"
#include <iostream>
#include <cstdlib>
using namespace brie;
void check(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
void column_virtual_space(size_t threshold) {
 Buffer b(threshold); b.insert(U"a\n123456\n\nxy"); b.cursor={0,1}; b.toggle(Mark::Column);
 for(int i=0;i<3;++i){b.horizontal(true,false);b.clamp();}
 check(b.cursor==Pos{0,4},"column right passes EOL without wrapping");
 b.cursor.row=2;b.clamp();check(b.cursor==Pos{2,4},"column vertical motion preserves virtual column on empty row");
 check(b.selected({0,4})&&b.selected({2,2})&&!b.selected({2,5}),"virtual rectangle geometry");
 auto original=b.text();auto scrap=b.copy();
 check(scrap.kind==Mark::Column&&scrap.text==U"    \n2345\n    ","copy pads virtual rectangle with spaces");
 check(b.text()==original,"virtual navigation and copy do not add spaces to source");
 b.cut(scrap);check(b.text()==U"a\n16\n\nxy","virtual column cut deletes only existing characters");
 check(b.undo()&&b.text()==original,"undo virtual rectangle cut");
 check(b.cursor==Pos{2,0},"undo clears column mark and clamps virtual cursor");
 Buffer dest(threshold);dest.insert(U">\n>\n>");dest.cursor={0,1};dest.paste(scrap);
 check(dest.text()==U">    \n>2345\n>    ","paste preserves rectangle width and empty rows");
 b.cursor={0,1};b.toggle(Mark::Column);b.horizontal(true,false);b.horizontal(false,false);
 check(b.cursor==Pos{0,1},"column left returns from virtual space without changing rows");
 b.horizontal(true,false);b.delete_to_end();check(b.text()==original,"delete to end in virtual space is harmless");
 b.toggle(Mark::Column);check(b.cursor==Pos{0,1},"toggle off clamps virtual cursor");
 b.horizontal(true,false);check(b.cursor==Pos{1,0},"normal right still wraps to next row");
 b.cursor={0,1};b.toggle(Mark::Column);b.horizontal(true,false);b.toggle(Mark::Exclusive);
 check(b.cursor==Pos{0,1}&&b.anchor==Pos{0,1},"switching mark modes leaves virtual space");
}
int main(){try{
 column_virtual_space(PageStore::default_threshold);column_virtual_space(0);
 Buffer b;b.insert(U"hello\nworld\n");check(b.line_count()==3,"split lines");check(b.undo(),"undo");check(b.text().empty(),"undo content");check(b.undo(true),"redo");
 b.cursor={0,1};b.toggle(Mark::Exclusive);b.cursor={0,4};check(b.copy().text==U"ell","exclusive mark");b.mark=Mark::None;b.toggle(Mark::Inclusive);b.cursor={0,1};check(b.copy().text==U"ello","inclusive reverse");
 Scrap s;b.cut(s);check(b.line(0)==U"h","cut selection");b.paste(s);check(b.line(0)==U"hello","paste selection");
 b.mark=Mark::None;b.cursor={0,1};b.toggle(Mark::Column);b.cursor={1,2};check(b.copy().text==U"el\nor","column copy");b.cut(s);check(b.line(0)==U"hlo"&&b.line(1)==U"wld","column cut");b.paste(s);check(b.line(0)==U"hello"&&b.line(1)==U"world","column paste");
 b.mark=Mark::None;b.cursor={1,2};s=b.copy();check(s.kind==Mark::Line&&s.text==U"world\n","unmarked line copy");b.cut(s);check(b.line(1).empty(),"line cut");b.paste(s);check(b.line(1)==U"world","line paste");
 b.mark=Mark::None;b.cursor={0,0};check(b.search(U"world"),"search");check(b.cursor.row==1,"search location");check(b.search(U"hello",true),"reverse search");check(b.replace_all(U"o",U"OO")==2,"replace count");
 Buffer unicode;unicode.insert(decode("café 日本\n"));check(encode(unicode.text())=="café 日本\n","unicode roundtrip");unicode.cursor={0,4};unicode.erase(true);check(unicode.line(0)==U"caf 日本","unicode erase");
 char dir[]="/tmp/brie-test-XXXXXX";check(mkdtemp(dir)!=nullptr,"temporary dir");auto file=std::string(dir)+"/test.txt";unicode.crlf=true;unicode.save(file);check(!unicode.dirty(),"save revision");auto loaded=Buffer::load(file);check(loaded.text()==unicode.text()&&loaded.crlf,"CRLF roundtrip");unicode.insert(U"x");check(unicode.dirty(),"modified");unicode.undo();check(!unicode.dirty(),"undo to saved");unicode.undo(true);check(unicode.dirty(),"redo from saved");std::filesystem::remove_all(dir);
 check(sequence("1;3A").key==Up&&sequence("1;3A").alt,"modified arrow");check(sequence("109;3u").ch==U'm'&&sequence("109;3u").alt,"kitty alt");check(sequence("57350;5u").key==Left&&sequence("57350;5u").ctrl,"kitty functional");check(sequence("17~").key==F6,"function key");check(sequence("200~").key==Paste,"bracketed paste");
 check(sequence("k").key==KeypadCopy&&sequence("m").key==KeypadCut&&sequence("j").key==KeypadUndo,"application keypad operators");
 check(sequence("57413u").key==KeypadCopy&&sequence("57411u").key==KeypadUndo,"kitty keypad operators");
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
