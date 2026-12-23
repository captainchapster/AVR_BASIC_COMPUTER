#pragma once
#define SLAVESELECT 4
#define WREN 6
#define WRDI 4
#define RDSR 5
#define READ 3
#define WRITE 2
struct SPIEEPROM{ SPIEEPROM(int){} void setup(){} uint8_t read_byte(long){return 255;} void write(long,uint8_t){} void write(long,uint8_t*,int){} };
