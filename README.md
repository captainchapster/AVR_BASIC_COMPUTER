# AVR_BASIC_COMPUTER

This work is an extension of Dan's AVR BASIC COMPUTER https://hackaday.io/project/2428-single-chip-avr-basic-computer-v03.
With the help of Claude Code I have been able to build upon the original TinyBasic Plus script to add new features
as well as clean up the existing code - optimising for the Atmega 1284p only.

A minimal computer (Atmega 1284p) that runs a BASIC interpreter.

Can build a Windows developer program to test out some of the functions within the terminal.

Build steps to compile on PC:

capta@AMDDesktop MINGW64 /d/Programming/AVR_BASIC_COMPUTER
$ g++ -DPC_BUILD -x c++ -std=c++17 -Wno-write-strings AVR_BASIC_COMPUTER.ino -o AVR_BASIC_PC.exe:

Note this is limited and does not show case the entire feature set as exists on the AVR implimentation.

You will need the following in addition to the parts for the build should you assemble the AVR computer:
 - A monitor that supports composite video
 - A 9V or 12V power supply
 - A PS2 keyboard