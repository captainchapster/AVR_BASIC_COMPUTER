#pragma once
#include "TVout.h"
#define PS2_UPARROW 11
#define PS2_LEFTARROW 8
#define PS2_RIGHTARROW 21
struct PS2uartKeyboard{ bool available(); int read(); pt2Funct begin(){return 0;} };
