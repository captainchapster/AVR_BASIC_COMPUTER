#pragma once
#include "TVout.h"
#define PS2_UPARROW 11
#define PS2_LEFTARROW 8
#define PS2_RIGHTARROW 21
#define PS2_PAGEUP 25
#define PS2_PAGEDOWN 26
inline void USART_recieve(){}
struct PS2uartKeyboard{ bool available(); int read(); pt2Funct begin(){return 0;} };
