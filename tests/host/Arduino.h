#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cmath>
#include <string>
#include <map>
#include <deque>
#define RAMEND 0x40FF
#define E2END 0xFFF
#define PROGMEM
#define PSTR(x) x
#define pgm_read_byte(p) (*(const unsigned char*)(p))
#define pgm_read_word(p) (*(p))
#define pgm_read_ptr(p) (*(p))
#define strncmp_P strncmp
#define strlen_P strlen
#define memcpy_P memcpy
#define memcmp_P memcmp
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define PB0 0
#define PD0 0
#define cli()
#define sei()
typedef bool boolean; typedef uint8_t byte;
extern volatile uint8_t DDRB,PORTB,PINB,DDRD,PORTD,PIND,TCCR2B,GPIOR0,GPIOR1,GPIOR2;
extern volatile uint8_t UCSR0A,UCSR0B,UDR0;   // the keyboard's USART: the rig has no colour card, so its interrupt stays off
#define RXC0 7
#define RXCIE0 7
#define ISR(v) void isr_##v()
#define PB6 6
#define PB1 1
#define PB2 2
#define PD6 6
#define PB3 3
#define PC3 3
#define PD4 4
// The TWI (I2C) unit: writing TWCR does the step at once (main.cpp), with a DS1307 on the
// bus when the RTC environment variable gives it a time
struct TwiCr { uint8_t v = 0; TwiCr &operator=(uint8_t x); TwiCr &operator|=(uint8_t x) { return *this = v | x; } operator uint8_t() const { return v; } };
extern TwiCr TWCR;
extern volatile uint8_t TWSR, TWBR, TWDR, DDRC, PORTC, PINC;
#define TWINT 7
#define TWEA 6
#define TWSTA 5
#define TWSTO 4
#define TWEN 2
#ifndef _BV
#define _BV(b) (1<<(b))
#endif
unsigned long millis(); void delay(unsigned long); inline void delayMicroseconds(int){}
void pinMode(int,int); int digitalRead(int); void digitalWrite(int,int); void analogWrite(int,int); int analogRead(int);
long random(long); void randomSeed(unsigned long);
inline char *host_ultoa(unsigned long v,char *b,int){sprintf(b,"%lu",v);return b;}
#define ultoa host_ultoa
// itoa is in avr-libc and MinGW but not in glibc (the Linux test run)
inline char *host_itoa(int v,char *b,int){sprintf(b,"%d",v);return b;}
#define itoa host_itoa
void oob(const char*);
void emit(char);
#define constrain(a,l,h) ((a)<(l)?(l):((a)>(h)?(h):(a)))
int stack_free();  // simulated: bytes left before the stack is considered full
