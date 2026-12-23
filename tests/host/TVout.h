#pragma once
#include "Arduino.h"
#define PAL 1
#define WHITE 1
#define BLACK 0
static const unsigned char font4x6[]={4,6,32},font6x8[]={6,8,32},font8x8[]={8,8,32},font8x8ext[]={8,8,32};
typedef void(*pt2Funct)();
#define UP 0
#define DOWN 1
#define INVERT 2
struct TVout{ int cx=0,cy=0; const unsigned char*f=font6x8; char g[224][209]; // g: character drawn at each pixel position
 uint8_t fb[26*224]; uint8_t*screen=fb; // the framebuffer, as on the chip: 26 bytes a row, leftmost pixel in the top bit
 TVout(){memset(g,' ',sizeof g);memset(fb,0,sizeof fb);}
 void begin(int,int,int){} unsigned char hres(){return 208;} unsigned char vres(){return 224;}
 void force_outstart(int){} void force_linestart(int){} void set_hbi_hook(pt2Funct){}
 void select_font(const unsigned char*p){f=p;} void set_cursor(uint8_t x,uint8_t y){cx=x;cy=y;}
 void clear_screen(){cx=cy=0;memset(g,' ',sizeof g);memset(fb,0,sizeof fb);emit('\f');}
 void shift(uint8_t n,int d){ if(d==DOWN){ memmove(g+n,g,(224-n)*209); memset(g,' ',n*209); } else { memmove(g,g+n,(224-n)*209); memset(g+224-n,' ',n*209); } }
 void print_char(uint8_t x,uint8_t y,unsigned char c){ put(x,y,c); }
 void draw_row(uint8_t y,uint16_t x0,uint16_t x1,uint8_t c){ if(y>=224||x1>208||x0>x1)oob("row"); else if(c==BLACK) for(uint16_t x=x0;x<x1;x++) g[y][x]=' '; }
 void put(int x,int y,char c){ if(y<0||y+f[1]>224||x+f[0]>208)oob("text"); else g[y][x]=c; }
 void line(){ if(cy>=224-f[1])shift(f[1],UP); else cy+=f[1]; }
 void dump(){ for(int y=0;y+f[1]<=224;y+=f[1]){ std::string l; for(int x=0;x+f[0]<=208;x+=f[0])l+=g[y][x]; while(!l.empty()&&l.back()==' ')l.pop_back(); printf("%s\n",l.c_str()); } }
 void wr(char c){ if(c=='\n'){cx=0;line();} else if(c=='\r')cx=0; else if(c==8){cx-=f[0];put(cx,cy,' ');}
  else if(c) {if(cx>=208-f[0]){cx=0;line();} put(cx,cy,c); cx+=f[0];} emit(c);}
 void print(const char*s){while(*s)wr(*s++);} void print(char c){wr(c);} void print(int n){char b[20];sprintf(b,"%d",n);print(b);}
 void printPGM(const char*s){print(s);}
 void set_pixel(uint8_t x,uint8_t y,char c){ if(getenv("PIX")) {char b[40];printf("[P%d,%d]",x,y);}
  if(x<208&&y<224){ uint8_t m=0x80>>(x&7),&b=fb[y*26+x/8]; if(c==1)b|=m; else if(c==0)b&=~m; else b^=m; } }
 unsigned char get_pixel(uint8_t x,uint8_t y){ return x<208&&y<224&&(fb[y*26+x/8]&(0x80>>(x&7))); }
 void draw_line(uint8_t a,uint8_t b,uint8_t c,uint8_t d,char){ if(a>208||b>224||c>208||d>224)return; if(b==224||d==224)oob("line"); }
 void draw_rect(uint8_t x,uint8_t y,uint8_t w,uint8_t h,char c,char fc=-1){draw_line(x,y,x+w,y,c);draw_line(x,y+h,x+w,y+h,c);}
 void draw_circle(uint8_t x,uint8_t y,uint8_t r,char,char fc=-1){ if((uint8_t)(y+r)>=224||(uint8_t)(y-r)>=224)oob("circle"); }
 void tone(unsigned,unsigned long=0){TCCR2B=1;} void noTone(){TCCR2B=0;} };
