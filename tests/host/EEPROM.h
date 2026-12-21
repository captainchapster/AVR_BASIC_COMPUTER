#pragma once
#include "Arduino.h"
struct EEP{ uint8_t m[4096]; EEP(){memset(m,255,4096);} uint8_t read(int a){if(a<0||a>4095)oob("eeprom");return m[a&4095];} void write(int a,uint8_t v){if(a<0||a>4095)oob("eeprom");m[a&4095]=v;} void update(int a,uint8_t v){write(a,v);} };
extern EEP EEPROM;
