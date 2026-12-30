# Hardware Roadmap

This is the plan for the next revisions of the board, from a cleaned-up rev 2 to a colour machine with proper sound. Nothing here is built yet. Each stage ends with a working computer, so the project can stop at any stage and still be finished.

## Design rules

Every revision has to keep to these:

1. **DIP and through-hole parts only.** Anyone should be able to solder the board by hand.
2. **Present-day parts only.** Everything must be in production and easy to buy. No genuine retro chips: no AY-3-8910, TMS9918, SID or Z80.
3. **AVR only.** The board can have as many chips as it needs, but every processor is an AVR. No RP2040, ESP32 or ARM helper doing the real work behind the scenes. It should stay an 80s-style DIP board with no cheating.
4. **80s specs, roughly.** RAM, resolution, colours and sound voices should feel like a home computer from the 1980s. CPU speed doesn't need to match: a 20 MHz AVR is far faster than a 1 MHz 6502.
5. **Long-term goal:** full colour graphics and proper multi-voice sound.

### Parts that look useful but break the rules

| Part | Why it's ruled out |
|---|---|
| CH340 USB-serial, CH9350 USB keyboard, CH376S USB storage | Surface-mount only |
| MAX3421E USB host | Surface-mount, and its library is too large for the RAM |
| ATmega2560 (external memory bus) | Surface-mount only |
| DS3231 real-time clock | SOIC only. The DS1307 (DIP-8) does the same job |
| AD725 colour encoder | Surface-mount and hard to get |
| RP2040, ESP32 video helpers | Not AVR |

DIP versions of the larger AVRs (ATmega1284P-PU) go in and out of stock. Check suppliers before committing a design to them.

## The architecture: one CPU, several "chips"

80s machines split the work between a main CPU and dedicated chips: the MSX, for example, had a Z80 plus a TMS9918 video chip and an AY-3-8910 sound chip. This machine does the same, except every chip is an AVR:

- **CPU:** the ATmega1284p runs BASIC, as it does now.
- **Sound chip:** an ATmega328P generates the voices.
- **Video chip:** a second ATmega1284p generates the picture.

The CPU sends short commands to the other chips over a system bus ("play this note", "draw this line"). The CPU gets its memory and time back, and each chip can be developed and tested on its own.

## Where the current board stands (rev 1.0)

From `resources/COMPUTER_SCHEMATIC.svg` and `resources/MEMORY_SCHEMATIC.svg`:

- **Already there:** a barrel jack with an L7805 regulator, a power LED, a 10-pin USBasp ISP header, PORT_A and PORT_B expansion headers, and a mini-DIN PS/2 keyboard socket.
- **Video:** monochrome PAL composite through resistors (TVout), 208×224 pixels.
- **Sound:** a piezo buzzer on pin 15 (PD7).
- **Storage:** one 6-pin STORAGE socket (+5V, GND, CS, SCK, MOSI, MISO). Either the SD card module or the 25LC640 memory card plugs in, one at a time, using CS on pin 4. The MEM_SELECT jumper (pin 9) tells the firmware which one is fitted.
- **The main limit:** 16 KB of RAM, of which the screen takes about 5.8 KB, so BASIC gets about 5.7 KB. The screen width is locked at 208 pixels because drawing a wider line takes more CPU cycles than one scan line allows.

## Stage 1: rev 2, a better version of the same machine

A draft of this board, in KiCad 9, is in [hardware/rev2](../hardware/rev2/README.md).

The firmware barely changes.

- **20 MHz crystal** instead of 16 MHz. The 1284p is rated for 20 MHz, and 25% more cycles per scan line could allow a wider screen (240–256 pixels). TVout's timing has to be reworked and tested first, so keep the board able to take a 16 MHz crystal until 20 MHz is proven. The sound chip runs on the same crystal, so its firmware would be rebuilt for 20 MHz too.
- **Serial header for the PC:** a 6-pin FTDI-style header (GND, CTS, 5V, TX, RX, DTR with a 100 nF auto-reset capacitor). The USB chip lives in the cable, so the board stays all-DIP. It allows flashing through a bootloader without the ISP programmer, and sending programs from the PC. Check which UART is free first, because the keyboard uses one.
- **Joystick port:** an Atari-style DE-9 socket, read through spare pins.
- **Real-time clock:** a DS1307 (DIP-8) with a 32.768 kHz crystal and a coin cell. BASIC could then add `TIME`/`DATE`, and saved files could get timestamps.
- **System bus connector**, for the sound and video chips in later stages: 8 data lines plus a few control lines, or SPI with one chip-select per chip. The pin choice needs working out against the firmware.
- **Storage options:**
  - Optional: a separate chip-select for each storage device, so the SD card and the EEPROM can both be fitted at once (to copy programs between them, for example).
  - Optional: a 25LC512 (DIP-8, 64 KB) memory card instead of the 25LC640 (8 KB). Its SPI commands are the same apart from a larger write page.
  - The SD socket is the one part that is hard to find through-hole. A socketed module on header pins, as now, is the fallback.
- **Optional extra RAM:** a 23LC1024 (DIP-8, 128 KB SPI RAM) for program storage. This needs significant firmware work: programs would be read through a small cache, so BASIC would run slower.
- **Optional USB-C power:** a through-hole, power-only USB-C socket with 5.1k resistors on CC1 and CC2 (check that the CC pins are through-hole too). The barrel jack and 7805 stay as the main supply.

## Stage 2: the sound chip

A draft is on the Rev 2 board itself: see [hardware/rev2/sound](../hardware/rev2/sound/README.md). It follows this plan with four voices (square, triangle, sawtooth and noise), ADSR envelopes, a 32-note queue per voice, and tunes played from text on the chip (`PLAY`'s music macro language), mixed at 19.5 kHz into PWM. It sits beside the system bus and shares its SPI lines, with its own chip select (BUS_CS2) and ready line (BUS_GPIO2), and feeds the board's LM386 amplifier. It began as a card stacked on the colour card, but a sound chip every machine has belongs on the main board: it costs a few pounds, and a stack meant a taller case. BASIC has `SOUND`, `ENVELOPE`, `PLAY`, `QUIET` and `PLAYING()`. Its firmware is written and runs on the emulator. It isn't built yet.

- An **ATmega328P** (DIP-28) acts as a 3–4 voice sound generator: square waves, noise and volume envelopes, similar to an AY-3-8910 or SID.
- **Output:** PWM through an RC filter into an LM386 amplifier (DIP-8), driving a small speaker through a volume knob.
- **BASIC:** new `SOUND` and `ENVELOPE` commands in the BBC Micro style. The CPU sends only a short command for each note.
- This stage also proves the chip-to-chip bus on an easy job before the video chip depends on it.

## Stage 3: the video chip, still monochrome

- A second **ATmega1284p** generates the picture. The existing TVout code moves onto it nearly unchanged.
- The CPU gets back the **~5.8 KB framebuffer**, which roughly doubles BASIC program space. It also gets back the time currently spent drawing the screen.
- Text, graphics (`PIXEL`, `LINE`, `BOX`, `CIRCLE`) and sprites become commands sent over the bus.
- The screen looks the same as now. The gain is memory and speed.

## Stage 4: colour

A draft of this card, for the Rev 2 system bus, is in [hardware/rev2/cards/colour_video](../hardware/rev2/cards/colour_video/README.md). It follows this plan with 16 colours (CGA's palette), and goes a step further on output: a switch on the card picks VGA (640 × 480 at 60 Hz, on a DE-15 HD socket) or 15 kHz RGB for SCART. Its firmware is written and runs on the emulator, in both modes. It isn't built yet.

### Spectrum-style attribute colour

The plan copies the ZX Spectrum:

- The picture is a **256×192 bitmap at one bit per pixel** (6,144 bytes).
- Each **8×8 cell** has one attribute byte that sets its foreground and background colour (32×24 = 768 bytes).
- That is 6,912 bytes in total, which fits in the video chip's 16 KB with room to spare. The result is **15 colours at 256×192**: real 80s specs.

### How the hardware does it

- The video AVR shifts the pixel bits out through its USART in SPI mode, which runs at up to half the clock rate with no CPU work per pixel. TVout today writes each pixel to a port pin in software, which costs several cycles per pixel and is why the screen width is limited.
- Every 8 pixels, the AVR writes that cell's attribute byte to a **74HC574** latch.
- **74HC157 multiplexers** use each pixel bit to select the foreground or background colour from the latch.
- A **resistor DAC** turns the selected colour into analogue RGB levels.

The 74HC chips do the fast per-pixel work, so the AVR only has to keep up with one cell every 8 pixels. 80s machines used logic chips the same way. The timing is still tight, so this stage needs a breadboard prototype before a PCB is designed.

### Which video output

| Output | Verdict |
|---|---|
| PAL composite colour | **Rejected.** Generating the colour signal in software is very hard, and the AVR colour console that does colour composite (the Uzebox) relies on the AD725 encoder chip, which is surface-mount and scarce. |
| RGB over SCART (15 kHz) | **First target.** The most authentic option: the BBC Micro and Amstrad CPC drove RGB monitors this way. The line timing is the same as the current composite output, so the video chip has an easy job. Modern TVs are dropping SCART, so some users will need a cheap upscaler. |
| VGA (31 kHz) | **Done, on the same card** (a switch picks it). It works on any monitor, but each line lasts half as long: 16 cycles a cell at 20 MHz, so the 384 picture lines are drawn with interrupts off, and the main computer sends between them. |

## Optional extras

- **Built-in keyboard:** mechanical key switches scanned by an ATmega328P, with the whole machine inside the keyboard case like a Commodore 64. PS/2 support can stay alongside it.
- **Cassette interface:** save and load programs as audio on any recorder or phone. An AVR can encode and decode it. It's slow, but very authentic.
