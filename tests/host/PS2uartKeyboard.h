#pragma once
#include "TVout.h"
#define PS2_UPARROW 11
struct PS2uartKeyboard{ bool available(); int read(); pt2Funct begin(){return 0;} };
