#pragma once
struct SPIEEPROM{ SPIEEPROM(int){} void setup(){} uint8_t read_byte(long){return 255;} void write(long,uint8_t){} void write(long,uint8_t*,int){} };
