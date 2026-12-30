// The sound chip (hardware/rev2/sound): a second AVR on the Rev 2 board, on the same SPI
// as the system bus: four voices, each with its own wave, envelope and queue of notes, so
// music plays while the program carries on.
// SOUND queues a note, PLAY a tune in the music macro language, ENVELOPE sets how a voice
// sounds, QUIET stops them all, and PLAYING(v) says whether voice v is still busy. With the
// chip, TONE, TONEW and NOTONE play on its voice 0. Without it TONE and SOUND use the
// speaker pin as before, one note at a time; ENVELOPE does nothing, and PLAY says NO
// SOUND CHIP.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.
//
// The chip listens on SPI while BUS_CS2 (PB3) is low, and takes a byte only while
// BUS_GPIO2 (PC3) is high: it drops it when a voice's queue is full and its buffer fills
// up behind it. With each byte it sends back its status: 0x40, plus a bit for each busy
// voice (1 << v), plus 0x10 while it still has bytes to deal with. BUS_CS2 taken low and
// high again with no byte is "stop", even while it waits. Its commands are listed at the
// top of its firmware (sound_chip.ino). Whether it is there is kept in GPIOR0 (SND_FITTED).
//
// The main CPU carries the chip's firmware (sound_fw.h, written by emulator/build.py) and
// programs it at power-on when it is blank or has another version: see snd_find().

#include "sound_fw.h"

static uint8_t snd_xfer(uint8_t b)
{
  PORTB &= ~_BV(PB3);
  b = SPI.transfer(b);
  PORTB |= _BV(PB3);
  delayMicroseconds(10);     // the chip takes about 8 us of its time for each byte, between samples
  return b;
}

// Does the chip answer? It sends its status with each byte. Two milliseconds a try.
static bool snd_answers(uint8_t tries)
{
  while (tries--) {
    snd_xfer(0); snd_xfer(0);
    if ((snd_xfer(0) & 0xE0) == 0x40) return true;
    delay(2);
  }
  return false;
}

// The CRC of what is in the chip's flash, over as many bytes as the firmware here has
static uint16_t snd_crc(void)
{
  snd_xfer(0x07); snd_xfer(SND_FW_SIZE & 0xFF); snd_xfer(SND_FW_SIZE >> 8);
  delay(30);                 // it takes about 8 ms to add up
  uint8_t lo = snd_xfer(0);
  return lo | snd_xfer(0) << 8;
}

// Look for the chip, at power-on. If it doesn't answer, or has other firmware than the one
// here (sound_fw.h), program it, and look again. It starts 65 ms after it is let go. With
// no chip (a rev 1 board, or the socket empty) this takes about 100 ms.
static void snd_find(void)
{
  PORTB |= _BV(PB3); DDRB |= _BV(PB3);    // BUS_CS2: high, an output
  DDRC &= ~_BV(PC3); PORTC |= _BV(PC3);   // BUS_GPIO2: an input, pulled up (high with no chip)
  SPI.begin();
  SPI.setClockDivider(SPI_CLOCK_DIV8);    // 2 MHz, as for the colour card
  if (!snd_answers(10) || snd_crc() != SND_FW_CRC) {
    if (!isp_enter()) return;             // no ATmega328P there
    disp_text(0, disp_rows() - 1, PSTR("WRITING THE SOUND CHIP"));
    bool done = snd_program();
    disp_clear();
    if (!done || !snd_answers(60)) return;
  }
  GPIOR0 |= SND_FITTED;
  snd_stop();
  snd_xfer(0x06);                         // everything as at power-on
}

// ---- programming it
// The chip's reset is on our PD4 (R24 pulls it up; on rev 1 PD4 is a spare header pin). Held low, the chip takes the AVR's
// serial programming instructions on the SPI, four bytes each; nothing else on the bus
// listens, as their chip selects are high.
static void snd_hold_reset(bool hold)
{
  PORTD &= ~_BV(PD4);
  if (hold) DDRD |= _BV(PD4);
  else DDRD &= ~_BV(PD4);                 // let go: R24 takes it high
}

static uint8_t isp(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
  SPI.transfer(a); SPI.transfer(b); SPI.transfer(c);
  return SPI.transfer(d);
}

// Until the chip has finished writing (its busy poll): false after 50 ms
static bool isp_wait(void)
{
  for (uint8_t n = 0; n < 50; n++) {
    if (!(isp(0xF0, 0, 0, 0) & 1)) return true;
    delay(1);
  }
  return false;
}

// Hold the chip in reset and put it in programming mode: true if it's an ATmega328P. False
// leaves it let go, and the SPI as it was.
static bool isp_enter(void)
{
  bool ok = false;
  SPI.setClockDivider(SPI_CLOCK_DIV128);  // 125 kHz: a new chip runs at 1 MHz, and takes a quarter of that
  for (uint8_t n = 0; n < 3 && !ok; n++) {
    snd_hold_reset(false); delayMicroseconds(100);
    snd_hold_reset(true); delay(25);
    SPI.transfer(0xAC); SPI.transfer(0x53);
    ok = SPI.transfer(0) == 0x53;         // the chip echoes the 0x53: it is listening
    SPI.transfer(0);
  }
  if (ok) ok = isp(0x30, 0, 0, 0) == 0x1E && isp(0x30, 0, 1, 0) == 0x95 && isp(0x30, 0, 2, 0) == 0x0F;
  if (!ok) {
    snd_hold_reset(false);
    SPI.setClockDivider(SPI_CLOCK_DIV8);
  }
  return ok;
}

// After isp_enter(): erase the chip and write sound_fw.h into it, and its fuses: its clock
// from ours on XTAL1 (lfuse E0), no boot loader (hfuse D9), brown-out at 2.7 V (efuse FD).
// Then let it go. False if it didn't take it.
static bool snd_program(void)
{
  bool ok = true;
  {
    if (isp(0x50, 0, 0, 0) == 0xE0) SPI.setClockDivider(SPI_CLOCK_DIV16);   // on our clock already: 1 MHz
    isp(0xAC, 0x80, 0, 0);                // chip erase
    ok = isp_wait();
    for (uint16_t at = 0; ok && at < SND_FW_SIZE; at += 128) {   // a page is 64 words
      for (uint8_t w = 0; w < 64; w++) {
        uint16_t i = at + 2 * w;
        isp(0x40, 0, w, i < SND_FW_SIZE ? pgm_read_byte(snd_fw + i) : 0xFF);
        isp(0x48, 0, w, i + 1 < SND_FW_SIZE ? pgm_read_byte(snd_fw + i + 1) : 0xFF);
      }
      isp(0x4C, at >> 9, (at >> 1) & 0xFF, 0);
      ok = isp_wait();
    }
    if (ok && isp(0x50, 0, 0, 0) != 0xE0) { isp(0xAC, 0xA0, 0, 0xE0); ok = isp_wait(); }
    if (ok && isp(0x58, 8, 0, 0) != 0xD9) { isp(0xAC, 0xA8, 0, 0xD9); ok = isp_wait(); }
    if (ok && (isp(0x50, 8, 0, 0) & 7) != 5) { isp(0xAC, 0xA4, 0, 0xFD); ok = isp_wait(); }
  }
  snd_hold_reset(false);
  SPI.setClockDivider(SPI_CLOCK_DIV8);
  return ok;
}

// Send a byte when the chip is ready for it. It waits only while a queue is full, for as
// long as it takes the notes in it to play; Esc stops that, and the chip. False then.
static bool snd_byte(uint8_t b)
{
  while (!(PINC & _BV(PC3)))
    if (breakcheck()) { snd_stop(); return false; }
  snd_xfer(b);
  return true;
}

static bool snd_word(uint16_t v)
{
  return snd_byte(v & 0xFF) && snd_byte(v >> 8);
}

// Stop: every voice silent, the chip's queues and buffer emptied
static void snd_stop(void)
{
  if (GPIOR0 & SND_FITTED) {
    PORTB &= ~_BV(PB3);
    delayMicroseconds(10);
    PORTB |= _BV(PB3);
    delay(1);                // the chip takes this long to empty its buffer
  }
#ifdef ENABLE_TONES
  TV.noTone();
#endif
}

// A note on voice v: queued (cmd 0x01), or at once, the voice's queue emptied first (0x02)
static bool snd_note(uint8_t cmd, uint8_t v, uint16_t f, uint16_t ms, uint8_t vol)
{
  return snd_byte(cmd) && snd_byte(v) && snd_word(f) && snd_word(ms) && snd_byte(vol);
}

// The chip's status, up to date: what it sends back with a byte is what it was as the byte
// before came in, so ask, give it time to catch up, and ask twice more
static uint8_t snd_status(void)
{
  snd_xfer(0);
  delayMicroseconds(300);
  snd_xfer(0);
  return snd_xfer(0);
}

// PLAYING(v): 1 while voice v has a note sounding or waiting, or the chip has bytes still to
// deal with. Without the chip: the speaker, for voice 0.
static short int snd_playing(short int v)
{
  if (v < 0 || v > 3) { fail(ERR_VALUE); return 0; }
  if (GPIOR0 & SND_FITTED) {
    uint8_t s = snd_status();
    return (s >> v & 1) || (s & 0x10) ? 1 : 0;
  }
#ifdef ENABLE_TONES
  return v == 0 && TCCR2B ? 1 : 0;
#else
  return 0;
#endif
}

// SOUND v, f, ms [, vol]  ENVELOPE v, wave, a, d, s, r  PLAY v, text$  QUIET
// False on an error, which it records itself unless it is a syntax error; with Esc pressed
// it sets *brk.
static bool sound_stmt(uint8_t kw, bool *brk)
{
  short int a[6];
  uint8_t n = 0;
  *brk = false;
  if (kw == KW_QUIET) {
    if (!at_eol()) return false;
    snd_stop();
    return true;
  }
  expression_error = 0;
  if (kw == KW_PLAY) {
    a[0] = expression();
    if (expression_error) return false;
    ignore_blanks();
    if (*txtpos != ',') return false;
    txtpos++;
    unsigned char text[STRING_SIZE];
    if (!str_expr(text) || !at_eol()) return false;
    if (a[0] < 0 || a[0] > 3) { fail(ERR_VALUE); return false; }
    if (!(GPIOR0 & SND_FITTED)) { fail(ERR_NOSOUND); return false; }
    uint8_t len = strlen((char *)text);
    if (!(snd_byte(0x04) && snd_byte(a[0]) && snd_byte(len))) { *brk = true; return true; }
    for (uint8_t i = 0; i < len; i++)
      if (!snd_byte(text[i])) { *brk = true; return true; }
    return true;
  }
  uint8_t most = kw == KW_SOUND ? 4 : 6, least = kw == KW_SOUND ? 3 : 6;
  while (1) {
    a[n++] = expression();
    if (expression_error) return false;
    ignore_blanks();
    if (n == most || *txtpos != ',') break;
    txtpos++;
  }
  if (!at_eol() || n < least) return false;
  if ((unsigned short)a[0] > 3) { fail(ERR_VALUE); return false; }
  if (kw == KW_ENVELOPE) {
    // wave 0-3, attack, decay and release in ms (0-32767), sustain 0-15
    if ((unsigned short)a[1] > 3 || a[2] < 0 || a[3] < 0 || (unsigned short)a[4] > 15 || a[5] < 0) {
      fail(ERR_VALUE); return false;
    }
    if (GPIOR0 & SND_FITTED)
      *brk = !(snd_byte(0x03) && snd_byte(a[0]) && snd_byte(a[1]) && snd_word(a[2]) &&
               snd_word(a[3]) && snd_byte(a[4]) && snd_word(a[5]));
    return true;
  }
  // SOUND: f 0 (a rest) to 9000 Hz, ms 0-32767, vol 0-15 (12 if it isn't given)
  if (n < 4) a[3] = 12;
  if (a[1] < 0 || a[1] > 9000 || a[2] < 0 || (unsigned short)a[3] > 15) { fail(ERR_VALUE); return false; }
  if (GPIOR0 & SND_FITTED) {
    *brk = !snd_note(0x01, a[0], a[1], a[2], a[3]);
    return true;
  }
  // The speaker: a note after the one before, as the chip would play them
#ifdef ENABLE_TONES
  while (TCCR2B) if (breakcheck()) { TV.noTone(); *brk = true; return true; }
  if (a[1] && a[3]) snd_on(a[1], a[2]);
  else *brk = wait_ms(a[2]);
#else
  *brk = wait_ms(a[2]);
#endif
  return true;
}

// TONE, TONEW and NOTONE with the chip: its voice 0, at full volume. False if Esc was
// pressed while it waited.
static bool snd_tone(uint16_t freq, uint16_t ms)
{
  if (!freq || !ms) return snd_byte(0x05) && snd_byte(0);
  return snd_note(0x02, 0, freq, ms, 15);
}
