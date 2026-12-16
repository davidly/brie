#pragma once
#include "editor.hpp"
#include <cerrno>
#include <csignal>
#include <iostream>
#include <deque>
#include <sstream>
#ifndef _WIN32
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#endif

namespace brie {
enum Key { None=0, Character=256, Escape, Enter, Backspace, Tab, Up, Down, Left, Right, Home, End, Insert, Delete, PageUp, PageDown, F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, KeypadCopy, KeypadCut, KeypadUndo, Paste, Eof };
struct Event { int key=None; char32_t ch=0; bool alt=false,ctrl=false,shift=false; Text paste; Event(int k=None,char32_t c=0,bool a=false,bool ct=false,bool sh=false):key(k),ch(c),alt(a),ctrl(ct),shift(sh){} };
inline Event ascii(char32_t c) { if(c==27)return {Escape}; if(c==13||c==10)return {Enter}; if(c==9)return {Tab}; if(c==127||c==8)return {Backspace}; if(c>=1&&c<=26)return {Character,U'a'+c-1,false,true}; return {Character,c}; }
inline Event sequence(std::string s) {
 if(s.empty())return {};
 char final=s.back(); s.pop_back(); std::vector<int> args; std::stringstream stream(s); std::string part;
 while(std::getline(stream,part,';')) { try { args.push_back(std::stoi(part)); } catch(...) {args.push_back(0);} }
 int code=args.empty()?0:args[0],mod=args.size()>1?std::max(0,args[1]-1):0; Event e; e.alt=mod&2; e.ctrl=mod&4; e.shift=mod&1;
 if(final=='u') {
  if(args.size()>1 && s.find(":3")!=std::string::npos)return {}; // release event
  e.key=Character; e.ch=static_cast<char32_t>(code);
  if(code==27)e.key=Escape; else if(code==13)e.key=Enter; else if(code==9)e.key=Tab; else if(code==127)e.key=Backspace;
  else if(code>=57344 && code<=57357) { static const int keys[]={Escape,Enter,Tab,Backspace,Insert,Delete,Left,Right,Up,Down,PageUp,PageDown,Home,End}; e.key=keys[code-57344]; }
  else if(code>=57364&&code<=57375)e.key=F1+code-57364;
  else if(code>=57399&&code<=57408)e.ch=static_cast<char32_t>(U'0'+code-57399);
  else if(code==57409)e.ch=U'.'; else if(code==57410)e.ch=U'/';
  else if(code==57411)e.key=KeypadUndo; else if(code==57412)e.key=KeypadCut; else if(code==57413)e.key=KeypadCopy;
  else if(code==57414)e.key=Enter; else if(code==57415)e.ch=U'='; else if(code==57416)e.ch=U',';
  else if(code>=57417 && code<=57426) { // Kitty keypad navigation (Num Lock off)
   static const int keys[]={Left,Right,Up,Down,PageUp,PageDown,Home,End,Insert,Delete};
   e.key=keys[code-57417];
  }
  return e;
 }
 // Terminal.app sends 25~ for Shift+F5 in some profiles; nsterm/rxvt use 31~.
 if(final=='~' && (code==25 || code==31)) {e.key=F5;e.shift=true;return e;}
 switch(final) { case 'A':e.key=Up;break;case 'B':e.key=Down;break;case 'C':e.key=Right;break;case 'D':e.key=Left;break;case 'H':e.key=Home;break;case 'F':e.key=End;break;case 'P':e.key=F1;break;case 'Q':e.key=F2;break;case 'R':e.key=F3;break;case 'S':e.key=F4;break;case 'M':e.key=Enter;break;case 'p':case 'q':case 'r':case 's':case 't':case 'u':case 'v':case 'w':case 'x':case 'y':e.key=Character;e.ch=static_cast<char32_t>(U'0'+final-'p');break;case 'n':e.key=Character;e.ch=U'.';break;case 'o':e.key=Character;e.ch=U'/';break;case 'l':e.key=Character;e.ch=U',';break;case 'k':e.key=KeypadCopy;break;case 'm':e.key=KeypadCut;break;case 'j':e.key=KeypadUndo;break;
 case '~':switch(code){case 1:case 7:e.key=Home;break;case 2:e.key=Insert;break;case 3:e.key=Delete;break;case 4:case 8:e.key=End;break;case 5:e.key=PageUp;break;case 6:e.key=PageDown;break;case 11:e.key=F1;break;case 12:e.key=F2;break;case 13:e.key=F3;break;case 14:e.key=F4;break;case 15:e.key=F5;break;case 17:e.key=F6;break;case 18:e.key=F7;break;case 19:e.key=F8;break;case 20:e.key=F9;break;case 21:e.key=F10;break;case 23:e.key=F11;break;case 24:e.key=F12;break;case 200:e.key=Paste;break;}break; }
 return e;
}
#ifdef _WIN32
} // namespace brie
#include "windows_terminal.hpp"
#else
inline volatile sig_atomic_t stopping=0;
inline void stop_handler(int) { stopping=1; }
class Terminal {
 termios original{}; bool active=false;
 std::deque<Event> queued;
 public:
 Terminal() { if(!isatty(0)||!isatty(1))throw std::runtime_error("Brie needs an interactive terminal"); if(tcgetattr(0,&original)<0)throw std::runtime_error("Cannot read terminal settings"); resume(); signal(SIGTERM,stop_handler); signal(SIGHUP,stop_handler); signal(SIGINT,stop_handler); }
 ~Terminal(){ suspend(); }
 void resume() { auto raw=original; raw.c_iflag&=~(BRKINT|ICRNL|INPCK|ISTRIP|IXON); raw.c_oflag&=~OPOST; raw.c_cflag|=CS8; raw.c_lflag&=~(ECHO|ICANON|IEXTEN|ISIG); raw.c_cc[VMIN]=0;raw.c_cc[VTIME]=1; if(tcsetattr(0,TCSAFLUSH,&raw)<0)throw std::runtime_error("Cannot enable raw mode"); active=true; std::cout<<"\033[?1049h\033[?7l\033[?2004h\033=\033[>1u\033[?25l"<<std::flush; }
 void suspend() { if(active) { std::cout<<"\033[0m\033[?25h\033[<u\033>\033[?2004l\033[?7h\033[?1049l"<<std::flush; tcsetattr(0,TCSAFLUSH,&original);active=false; } }
 void paint(const std::string& output) { if(!output.empty())std::cout<<output<<std::flush; }
 std::pair<int,int> size() { winsize w{}; ioctl(1,TIOCGWINSZ,&w);return {w.ws_col? w.ws_col:80,w.ws_row?w.ws_row:24}; }
 int byte(int timeout=100) { pollfd p{0,POLLIN,0}; int r=poll(&p,1,timeout); if(r<=0)return -1; unsigned char c; auto n=read(0,&c,1); if(n==1)return c; if(n==0)return -2;return -1; }
 Event read_key(bool option) {
  if(!queued.empty()){auto e=std::move(queued.front());queued.pop_front();return e;}
  return read_input(option);
 }
 void check_cancel(bool option) {
  if(stopping)throw std::runtime_error("Operation interrupted");
  pollfd p{0,POLLIN,0};
  if(queued.size()<64 && poll(&p,1,0)>0) {
   auto e=read_input(option);
   if(e.key==Escape)throw std::runtime_error("Operation cancelled");
   if(e.key==Eof){stopping=1;throw std::runtime_error("Terminal disconnected");}
   if(e.key!=None)queued.push_back(std::move(e));
  }
 }
 Event read_input(bool option) { int b=byte(); if(b==-2)return {Eof};if(b<0)return {}; bool alt=false;
 if(b==27) { b=byte(45); if(b<0)return {Escape}; if(b=='['||b=='O') { std::string s; for(int i=0;i<100;++i) { int c=byte(100);if(c<0)return {};s+=static_cast<char>(c);if(c>=0x40&&c<=0x7e)break; } Event e=sequence(s); if(e.key==Paste) { std::string raw; while(!stopping) { int c=byte();if(c==-2)break;if(c<0)continue;raw+=static_cast<char>(c); if(raw.size()>=6&&raw.compare(raw.size()-6,6,"\033[201~")==0) {raw.resize(raw.size()-6);break;} } try{ e.paste=decode(raw); }catch(...){e.paste=U"[invalid UTF-8 paste]";} Text clean; for(size_t i=0;i<e.paste.size();++i) { auto c=e.paste[i];if(c==U'\r') {clean+=U'\n';if(i+1<e.paste.size()&&e.paste[i+1]==U'\n')++i;}else if(c>=32||c==U'\n'||c==U'\t')clean+=c;}e.paste=std::move(clean); } return e; } alt=true; }
 char32_t cp=static_cast<char32_t>(b); if(b>=128) { int n=(b&0xe0)==0xc0?1:(b&0xf0)==0xe0?2:(b&0xf8)==0xf0?3:-1;if(n<0)return {}; std::string s(1,static_cast<char>(b));while(n--) {int c=byte(100);if(c<128||c>191)return {};s+=static_cast<char>(c);}try{cp=decode(s)[0];}catch(...){return {};} }
 auto e=ascii(cp);e.alt=alt;
 if(option&&!alt&&cp==U'–')return {Character,U'-',true}; // US Option+Minus
 if(option&&!alt) { const Text chars=U"å∫ç∂´ƒ©˙ˆ∆˚¬µ˜øπœ®ß†¨√∑≈¥Ω";auto p=chars.find(cp);if(p!=Text::npos){e={Character,static_cast<char32_t>(U'a'+p),true};} }
 return e; }
};
}
#endif
