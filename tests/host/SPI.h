#pragma once
#include <stdint.h>
#define SPI_CLOCK_DIV8 0x05
#define SPI_CLOCK_DIV16 0x01
#define SPI_CLOCK_DIV128 0x03
struct SPIClass{ void begin(){} void setClockDivider(uint8_t){} uint8_t transfer(uint8_t){return 0xFF;} };   // no card on the bus
static SPIClass SPI;
