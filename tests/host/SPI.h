#pragma once
#include <stdint.h>
struct SPIClass{ void begin(){} uint8_t transfer(uint8_t){return 0xFF;} };   // no card on the bus
static SPIClass SPI;
