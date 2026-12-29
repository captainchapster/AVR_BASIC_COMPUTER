#include "Arduino.h"
#include "TVout.h"
#include "PS2uartKeyboard.h"
#include "EEPROM.h"
#include "SD.h"
#include <iostream>
#include "../../emulator/ds1307.h"
extern TVout TV;
volatile uint8_t DDRB,PORTB,PINB=255,DDRD,PORTD,PIND=255,TCCR2B,GPIOR0,GPIOR1,GPIOR2; volatile uint8_t UCSR0A,UCSR0B,UDR0; volatile long remainingToneVsyncs;
EEP EEPROM; SDC SD; std::map<std::string,std::string> sdf; bool sdok=false;
static unsigned long T=0,D=0; static long out=0;
// The clock chip: only with RTC=YYYY-MM-DDTHH:MM:SS, its time when the rig starts. It ticks with millis().
volatile uint8_t TWSR=0xF8,TWBR,TWDR,DDRC,PORTC,PINC=255; TwiCr TWCR;
static Ds1307 rtc; static bool rtc_in=false, twi_started=false; static int twi_mode=0;
TwiCr &TwiCr::operator=(uint8_t x){
 static bool init=false; if(!init){init=true; int y,mo,d,h,mi,s; const char*e=getenv("RTC");
  if(e&&sscanf(e,"%d-%d-%dT%d:%d:%d",&y,&mo,&d,&h,&mi,&s)==6){rtc_in=true;rtc.set(y,mo,d,h,mi,s);} }
 v=x&0x7F; rtc.now=T/1000.0;
 if(!(x&_BV(TWEN))){twi_started=false;twi_mode=0;return *this;}
 if(!(x&_BV(TWINT)))return *this;
 if(x&_BV(TWSTO)){ if(twi_started&&rtc_in)rtc.stop(); twi_started=false; twi_mode=0; v&=~_BV(TWSTO); if(!(x&_BV(TWSTA)))return *this; }
 uint8_t st;
 if(x&_BV(TWSTA)){ st=twi_started?0x10:0x08; twi_started=true; twi_mode=3; }
 else if(twi_mode==3){ bool ack=rtc_in&&rtc.addr(TWDR); if(TWDR&1){st=ack?0x40:0x48;twi_mode=ack?2:0;} else {st=ack?0x18:0x20;twi_mode=ack?1:0;} }
 else if(twi_mode==1) st=rtc_in&&rtc.write(TWDR)?0x28:0x30;
 else if(twi_mode==2){ bool ack=x&_BV(TWEA); TWDR=rtc_in?rtc.read():0xFF; st=ack?0x50:0x58; }
 else return *this;
 TWSR=(TWSR&3)|st; v|=0x80; return *this; }
std::deque<std::string> steps; std::string cur; static long miss=0;
unsigned long millis(){return T++;} void delay(unsigned long n){if(n>1000000){printf("<HANG delay %lu>",n);exit(3);}T+=n;}
void pinMode(int p,int m){if(getenv("PIN"))printf("<pin %d %d>",p,m);} int digitalRead(int){return 0;} void digitalWrite(int,int){} void analogWrite(int,int){} int analogRead(int){return 0;}
static unsigned long sd_=1; long random(long n){sd_=sd_*1103515245u+12345u;return n?(long)((sd_>>16)&0x7fff)%n:0;} void randomSeed(unsigned long s){sd_=s;}
void oob(const char*w){printf("<OOB %s>",w);}
void emit(char c){putchar(c=='\f'?'~':c);if(++out>300000){printf("<FLOOD>");exit(4);}}
bool PS2uartKeyboard::available(){ if(!cur.empty())return true;
 static const long wait=getenv("KEYWAIT")?atol(getenv("KEYWAIT")):30000; // polls before the next line is typed
 if(++miss>wait){miss=0; if(steps.empty()){ if(getenv("SCREEN")){printf("\n<SCREEN>\n");TV.dump();}printf("\n<T=%lu>\n",T);fflush(stdout);_Exit(0);} cur=steps.front();steps.pop_front();return !cur.empty();} return false;}
int PS2uartKeyboard::read(){ if(cur.empty())return -1; miss=0;int c=(unsigned char)cur[0];cur.erase(0,1);return c;}
static char *stack_top;
int stack_free(){ char c; return 200000-(int)(stack_top-&c); }
void setup(); void loop();
int main(){ char base; stack_top=&base; setvbuf(stdout,0,_IOFBF,1<<20); std::string l;
 while(std::getline(std::cin,l)){ if(!l.empty()&&l.back()=='\r')l.pop_back();
  if(l.rfind("@sd ",0)==0){ auto q=l.find(' ',4); std::string b; for(size_t i=q+1;i<l.size();i++) if(l[i]=='\\'&&l[i+1]=='n'){b+='\n';i++;} else b+=l[i]; sdf[l.substr(4,q-4)]=b; }
  else if(l=="@esc")steps.push_back("\x1b"); else if(l=="@up")steps.push_back("\x0b"); else if(l=="@enter")steps.push_back("\r");
  else if(l.rfind("@left",0)==0||l.rfind("@right",0)==0||l.rfind("@bs",0)==0){ size_t i=l.find(' '); int n=i==std::string::npos?1:atoi(l.c_str()+i); steps.push_back(std::string(n,l[1]=='l'?8:l[1]=='r'?21:127)); }
  else if(l=="@tab")steps.push_back("\t"); else if(l=="@pgup")steps.push_back("\x19"); else if(l=="@pgdn")steps.push_back("\x1a");
  else if(l=="@down")steps.push_back("\n"); else if(l.rfind("@wait",0)==0)steps.push_back(""); else if(l.rfind("@key ",0)==0)steps.push_back(l.substr(5)); else steps.push_back(l+"\r"); }
 setup(); while(1)loop(); }
