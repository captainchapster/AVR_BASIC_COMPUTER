# AVR_BASIC_COMPUTER

A minimal computer (Atmega 1284p) that runs a BASIC interpreter.

Can build a Windows developer program to test out some of the functions within the terminal.

Build steps to compile on PC:

capta@AMDDesktop MINGW64 /d/Programming/AVR_BASIC_COMPUTER
$ g++ -DPC_BUILD -x c++ -std=c++17 -Wno-write-strings AVR_BASIC_COMPUTER.ino -o AVR_BASIC_PC.exe:

