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

static uint8_t snd_xfer(uint8_t b)
{
  PORTB &= ~_BV(PB3);
  b = SPI.transfer(b);
  PORTB |= _BV(PB3);
  delayMicroseconds(4);      // the chip takes 2 us to put a byte away
  return b;
}

// Look for the chip, at power-on: it answers a byte with its status. It starts as quickly
// as the main chip, but is given 20 ms in case it is a little behind.
static void snd_find(void)
{
  PORTB |= _BV(PB3); DDRB |= _BV(PB3);    // BUS_CS2: high, an output
  DDRC &= ~_BV(PC3); PORTC |= _BV(PC3);   // BUS_GPIO2: an input, pulled up (high with no chip)
  SPI.begin();
  SPI.setClockDivider(SPI_CLOCK_DIV8);    // 2 MHz, as for the colour card
  for (uint8_t n = 0; n < 10; n++) {
    snd_xfer(0); snd_xfer(0);
    if ((snd_xfer(0) & 0xE0) == 0x40) {
      GPIOR0 |= SND_FITTED;
      snd_stop();
      snd_xfer(0x06);                     // everything as at power-on
      return;
    }
    delay(2);
  }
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
