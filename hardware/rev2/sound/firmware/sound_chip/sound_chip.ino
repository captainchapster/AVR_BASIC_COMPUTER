// The sound chip's firmware: an ATmega328P as a four-voice sound chip, clocked at 16 MHz by
// the main CPU's crystal (its XTAL2 into this chip's XTAL1).
//
// Each voice plays a square, triangle, sawtooth or noise wave, with its own volume and
// envelope (attack, decay, sustain, release), and a queue of up to 32 notes, so a tune
// plays on its own while the main computer carries on. The four voices are added up
// 19536 times a second (every 819 cycles) into an 8-bit PWM on OC0A (PD6), 62.5 kHz; an RC
// stage on the board smooths it, and it goes into the amplifier's mixer (R25, C23, R26).
//
// The main computer talks to it on SPI while BUS_CS2 is low (the chip's SS, PB2). The chip
// may take a byte only while BUS_GPIO2 (its PD7) is high: it drops it when its 256-byte
// buffer is three-quarters full, which happens only when a voice's queue is full and the
// chip waits for a note to finish. BUS_CS2 taken low and high again with no byte sent is
// "stop": the chip empties its buffer, forgets the command it was reading and goes quiet,
// even while it is waiting for room in a queue (BASIC's QUIET, and Esc). With every byte
// the chip sends back its status:
//   0x40, plus 1 << v for each voice v that is sounding or has notes queued, plus 0x10 if
//   it is still waiting to put bytes it has into a full queue.
// The commands (v is the voice, 0-3; words are low byte first; times are milliseconds):
//   0x00                      nothing (a status poll)
//   0x01 v f(2) ms(2) vol     queue a note: f Hz (0 is a rest), vol 0-15
//   0x02 v f(2) ms(2) vol     the same, at once: voice v's queue is emptied first (TONE)
//   0x03 v wave a(2) d(2) s r(2)  the voice's sound: wave 0 square, 1 triangle, 2 sawtooth,
//                             3 noise; attack, decay and release times; sustain level 0-15
//   0x04 v n text(n)          play text, in the music macro language (see mml_char)
//   0x05 v                    stop voice v at once, and empty its queue; v 4 or more: all
//   0x06                      everything back as at power-on
//   0x07 n(2)                 the CRC-16 of the first n bytes of this chip's flash: the next
//                             two bytes sent back are it, low byte first, instead of the
//                             status. The main computer compares it with the firmware it
//                             carries, and writes that into this chip if they differ.
//
// The firmware is built with arduino-cli (Arduino Uno's core, at 16 MHz): see run.py. The main
// computer carries it (sound_fw.h, which emulator/build.py writes) and programs it in.

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <util/crc16.h>

#define VOICES 4
#define QLEN 32                       // notes queued a voice (a power of 2)
#define RATE_CYCLES ((uint16_t)(F_CPU / 19531.25 + 0.5))   // a sample every 819 cycles at 16 MHz

struct Note { uint16_t inc, ms, gate; uint8_t vol; };

enum { OFF, ATTACK, DECAY, SUSTAIN, RELEASE };

struct Voice {
  // the sample interrupt reads these
  volatile uint16_t inc;              // added to phase each sample: f * 65536 / 19531.25
  uint16_t phase;
  volatile uint8_t level;             // 0-255: the envelope times the note's volume
  volatile uint8_t wave;
  int8_t noise;
  // the envelope, a step a millisecond
  uint8_t stage, sus, vol;
  uint16_t env;                       // 0-0xFF00
  uint16_t a_step, d_step, r_step;
  uint16_t left, gate_left;           // what is left of the note, and of the time it is held
  // the queue
  Note q[QLEN];
  uint8_t qh, qt;
  // PLAY's settings, kept from one string to the next
  uint8_t oct, len, tempo, mvol;
};
static Voice vc[VOICES];

static uint16_t lfsr = 0xACE1;
static volatile uint8_t ticks;        // milliseconds, counted by the sample interrupt

// ------------------------------------------------------------------ the sound
// Every RATE_CYCLES: each voice's wave at its phase, times its level, added up. It lets the
// SPI interrupt in (ISR_NOBLOCK), so no byte from the main computer is ever held up.
#define VOICE_OUT(n) do { \
    Voice &c = vc[n]; \
    uint16_t p = c.phase, np = p + c.inc; c.phase = np; \
    uint8_t hi = np >> 8; int8_t s; \
    switch (c.wave) { \
    case 0: s = (hi & 0x80) ? -127 : 127; break; \
    case 1: s = (int8_t)(((hi & 0x80) ? (uint8_t)~(hi << 1) : (uint8_t)(hi << 1)) - 128); break; \
    case 2: s = (int8_t)(hi - 128); break; \
    default: \
      if ((p ^ np) & 0x1000) { lfsr = (lfsr >> 1) ^ (-(lfsr & 1) & 0xB400); c.noise = (int8_t)lfsr; } \
      s = c.noise; \
    } \
    sum += (int16_t)(s * (int16_t)c.level) >> 8; \
  } while (0)

ISR(TIMER1_COMPA_vect, ISR_NOBLOCK)
{
  int16_t sum = 0;
  VOICE_OUT(0); VOICE_OUT(1); VOICE_OUT(2); VOICE_OUT(3);
  sum >>= 1;                          // one voice at full volume is half the range
  if (sum > 127) sum = 127; else if (sum < -128) sum = -128;
  OCR0A = (uint8_t)(sum + 128);
  static uint16_t acc;                // a millisecond is F_CPU / 1000 cycles
  acc += RATE_CYCLES;
  if (acc >= F_CPU / 1000) { acc -= F_CPU / 1000; ticks++; }
}

// ------------------------------------------------------------------ the bus
static volatile uint8_t ring[256];
static volatile uint8_t rhead, rtail;
static volatile uint8_t status = 0x40;
static volatile uint8_t reply_n, reply_hi;   // 0x07's answer: its high byte, still to go

#define READY_ON() (PORTD |= _BV(PD7))
#define READY_OFF() (PORTD &= ~_BV(PD7))

static volatile uint8_t spi_count, aborts;

ISR(SPI_STC_vect)
{
  uint8_t b = SPDR;
  if (reply_n) { SPDR = reply_hi; reply_n = 0; } else SPDR = status;
  uint8_t h = rhead;
  ring[h] = b;
  rhead = ++h;
  spi_count++;
  if ((uint8_t)(h - rtail) > 192) READY_OFF();
}

// SS changed. Each time it has gone high again: was a byte sent while it was low? If not,
// it was a stop. (A byte that has just come in, with SPIF set and its interrupt still to
// run, counts: this interrupt comes first.)
ISR(PCINT0_vect)
{
  static uint8_t seen;
  if (!(PINB & _BV(PB2))) return;
  if (spi_count == seen && !(SPSR & _BV(SPIF))) aborts++;
  seen = spi_count + ((SPSR & _BV(SPIF)) ? 1 : 0);
}

static bool avail() { return rhead != rtail; }
static uint8_t peek() { return ring[rtail]; }
static void pop()
{
  rtail++;
  if ((uint8_t)(rhead - rtail) < 128) READY_ON();
}

// ------------------------------------------------------------------ notes
// The phase steps of the top octave, C8 to B8; an octave lower is half of each
static const uint16_t inc8[12] PROGMEM = {14046, 14881, 15766, 16704, 17697, 18749, 19864, 21045, 22297, 23622, 25027, 26515};

static uint16_t hz_inc(uint16_t f)    // f * 65536 / 19531.25
{
  if (f > 9000) f = 9000;
  return (uint16_t)(((uint32_t)f * 219902UL) >> 16);
}

static bool q_full(Voice &c) { return (uint8_t)(c.qh - c.qt) >= QLEN; }
static bool q_push(Voice &c, uint16_t inc, uint16_t ms, uint16_t gate, uint8_t vol)
{
  if (q_full(c)) return false;
  Note &n = c.q[c.qh % QLEN];
  n.inc = inc; n.ms = ms; n.gate = gate; n.vol = vol > 15 ? 15 : vol;
  c.qh++;
  return true;
}

static void set_env(Voice &c, uint8_t wave, uint16_t a, uint16_t d, uint8_t s, uint16_t r)
{
  if (s > 15) s = 15;
  c.wave = wave & 3;
  c.sus = s * 17;
  c.a_step = a ? (uint16_t)(0xFF00UL / a) : 0xFF00; if (!c.a_step) c.a_step = 1;
  c.d_step = d ? (uint16_t)((0xFF00UL - ((uint16_t)c.sus << 8)) / d) : 0xFF00; if (!c.d_step) c.d_step = 1;
  c.r_step = r ? (uint16_t)(0xFF00UL / r) : 0xFF00; if (!c.r_step) c.r_step = 1;
}

static void stop(Voice &c)
{
  c.qt = c.qh; c.left = c.gate_left = 0;
  c.stage = OFF; c.env = 0; c.level = 0;
}

static void defaults()
{
  for (uint8_t v = 0; v < VOICES; v++) {
    Voice &c = vc[v];
    stop(c);
    set_env(c, 0, 2, 150, 10, 25);    // a square wave, a little pluck at the start
    c.vol = 12;
    c.oct = 4; c.len = 4; c.tempo = 120; c.mvol = 12;
  }
}

// A millisecond of a voice: the next note when one ends, and the envelope.
static void voice_ms(Voice &c)
{
  if (!c.left && c.qt != c.qh) {
    Note &n = c.q[c.qt % QLEN];
    c.left = n.ms; c.gate_left = n.gate; c.vol = n.vol;
    if (n.inc && n.gate) {            // a rest keeps the last note's pitch while it fades
      cli(); c.inc = n.inc; sei();
      c.stage = ATTACK;               // from where the envelope is: no click between notes
    } else if (c.stage != OFF) c.stage = RELEASE;
    c.qt++;
  }
  if (c.left) c.left--;
  if (c.gate_left && !--c.gate_left && c.stage != OFF) c.stage = RELEASE;
  switch (c.stage) {
  case ATTACK:
    if (c.env >= 0xFF00 - c.a_step) { c.env = 0xFF00; c.stage = DECAY; } else c.env += c.a_step;
    break;
  case DECAY: {
    uint16_t s = (uint16_t)c.sus << 8;
    if (c.env <= s + c.d_step) { c.env = s; c.stage = SUSTAIN; } else c.env -= c.d_step;
    break;
  }
  case RELEASE:
    if (c.env <= c.r_step) { c.env = 0; c.stage = OFF; } else c.env -= c.r_step;
    break;
  }
  c.level = (uint8_t)(((c.env >> 8) * (uint16_t)(c.vol * 17)) >> 8);
}

// ------------------------------------------------------------------ PLAY
// The music macro language, as on the MSX and in GW-BASIC:
//   C D E F G A B   a note, then # or + for a sharp, - for a flat, a length, and dots
//   R (or P)        a rest, with a length and dots
//   O n             octave 0-8 (O4 has the A at 440 Hz); < and > go down and up one
//   L n             the length of notes without one: 1 a whole note, 4 a quarter, 8 an eighth...
//   T n             tempo: quarter notes a minute, 32-255
//   V n             volume 0-15
// Anything else, spaces too, is skipped. A note is held for 7/8 of its length.
static struct {
  uint8_t voice, left;                // the string being played, and how much of it is left
  uint8_t pend;                       // 'N' a note, 'R' a rest, 'O' 'L' 'T' 'V' a setting, 0 none
  int8_t semis; uint8_t dots; bool has_num; uint16_t num;
} mml;

static bool mml_finish()              // the note or setting being read is complete
{
  Voice &c = vc[mml.voice];
  switch (mml.pend) {
  case 'N': case 'R': {
    if (q_full(c)) return false;      // wait for room
    uint8_t len = mml.has_num && mml.num >= 1 && mml.num <= 64 ? mml.num : c.len;
    uint16_t ms = (uint16_t)(240000UL / ((uint16_t)c.tempo * len)), add = ms / 2;
    for (uint8_t i = 0; i < mml.dots; i++) { ms += add; add /= 2; }
    if (mml.pend == 'R') q_push(c, 0, ms, 0, c.mvol);
    else {
      int16_t n = c.oct * 12 + mml.semis;
      if (n < 0) n = 0; if (n > 107) n = 107;
      uint16_t inc = pgm_read_word(&inc8[n % 12]) >> (8 - n / 12);
      q_push(c, inc, ms, ms - ms / 8, c.mvol);
    }
    break;
  }
  case 'O': if (mml.has_num && mml.num <= 8) c.oct = mml.num; break;
  case 'L': if (mml.has_num && mml.num >= 1 && mml.num <= 64) c.len = mml.num; break;
  case 'T': if (mml.has_num && mml.num >= 32 && mml.num <= 255) c.tempo = mml.num; break;
  case 'V': if (mml.has_num && mml.num <= 15) c.mvol = mml.num; break;
  }
  mml.pend = 0;
  return true;
}

static bool mml_char(uint8_t ch)      // false: wait (a queue is full) and give it again
{
  if (ch >= 'a' && ch <= 'z') ch -= 32;
  if (mml.pend) {
    if (ch >= '0' && ch <= '9') {
      if (mml.num < 1000) mml.num = mml.num * 10 + (ch - '0');
      mml.has_num = true;
      return true;
    }
    if (mml.pend == 'N' || mml.pend == 'R') {
      if (ch == '.') { mml.dots++; return true; }
      if (mml.pend == 'N' && !mml.has_num && !mml.dots) {
        if (ch == '#' || ch == '+') { mml.semis++; return true; }
        if (ch == '-') { mml.semis--; return true; }
      }
    }
    if (!mml_finish()) return false;
  }
  static const int8_t base[7] PROGMEM = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G
  Voice &c = vc[mml.voice];
  mml.has_num = false; mml.num = 0; mml.dots = 0;
  if (ch >= 'A' && ch <= 'G') { mml.pend = 'N'; mml.semis = pgm_read_byte(&base[ch - 'A']); }
  else if (ch == 'R' || ch == 'P') mml.pend = 'R';
  else if (ch == 'O' || ch == 'L' || ch == 'T' || ch == 'V') mml.pend = ch;
  else if (ch == '<') { if (c.oct) c.oct--; }
  else if (ch == '>') { if (c.oct < 8) c.oct++; }
  return true;
}

// ------------------------------------------------------------------ commands
static uint8_t cmd, need, got, args[10];
static bool playing_text;             // reading the text of a 0x04

static uint8_t arg_count(uint8_t c)
{
  switch (c) {
  case 0x01: case 0x02: return 6;
  case 0x03: return 9;
  case 0x04: return 2;
  case 0x05: return 1;
  case 0x07: return 2;
  default: return 0;
  }
}

// Does one step of the bytes waiting: false if there is nothing it can do now.
static bool command_step()
{
  if (playing_text) {
    if (!mml.left) { if (!mml_finish()) return false; playing_text = false; return true; }
    if (!avail()) return false;
    if (!mml_char(peek())) return false;
    pop(); mml.left--;
    return true;
  }
  if (!avail()) return false;
  if (!need && !got) {                // a new command
    cmd = peek(); pop();
    need = arg_count(cmd); got = 0;
    if (cmd == 0x06) defaults();
    return true;
  }
  if (got < need) { args[got++] = peek(); pop(); }
  if (got < need) return true;
  uint8_t v = args[0];
  Voice &c = vc[v & 3];
  switch (cmd) {
  case 0x02:
    stop(c);
    // fall through
  case 0x01: {                        // (0x02 starts from silence, at the next millisecond)
    if (q_full(c)) return false;      // waits here, and the bytes behind it in the buffer
    uint16_t f = args[1] | args[2] << 8, ms = args[3] | args[4] << 8;
    q_push(c, f ? hz_inc(f) : 0, ms, f ? ms : 0, args[5]);
    break;
  }
  case 0x03:
    set_env(c, args[1], args[2] | args[3] << 8, args[4] | args[5] << 8, args[6], args[7] | args[8] << 8);
    break;
  case 0x04:
    mml.voice = v & 3; mml.left = args[1]; mml.pend = 0;
    playing_text = true;
    break;
  case 0x05:
    if (v >= VOICES) for (uint8_t i = 0; i < VOICES; i++) stop(vc[i]);
    else stop(c);
    break;
  case 0x07: {                        // the CRC of the first n bytes of flash
    uint16_t n = args[0] | args[1] << 8, crc = 0xFFFF;
    for (uint16_t a = 0; a < n; a++) crc = _crc16_update(crc, pgm_read_byte(a));
    cli(); SPDR = crc & 0xFF; reply_hi = crc >> 8; reply_n = 1; sei();
    break;
  }
  }
  need = got = 0;
  return true;
}

static void update_status()
{
  uint8_t s = 0x40;
  for (uint8_t v = 0; v < VOICES; v++) {
    Voice &c = vc[v];
    if (c.stage != OFF || c.left || c.qt != c.qh) s |= 1 << v;
  }
  if (avail() || playing_text || need) s |= 0x10;
  status = s;
}

// ------------------------------------------------------------------ start
void setup()
{
  cli();
  TIMSK0 = 0;                         // the Arduino core's millis() timer: not used
  defaults();
  // the audio: timer 0's fast PWM on OC0A (PD6), at the clock / 256: 62.5 kHz, silence at the middle
  DDRD |= _BV(PD6) | _BV(PD7);
  OCR0A = 128;
  TCCR0A = _BV(COM0A1) | _BV(WGM01) | _BV(WGM00);
  TCCR0B = _BV(CS00);
  // the sample clock: timer 1, CTC, every RATE_CYCLES
  TCCR1A = 0;
  TCCR1B = _BV(WGM12) | _BV(CS10);
  OCR1A = RATE_CYCLES - 1;
  TIMSK1 = _BV(OCIE1A);
  // SPI slave: MISO an output (it is driven only while SS is low)
  DDRB = (DDRB & ~(_BV(PB2) | _BV(PB3) | _BV(PB5))) | _BV(PB4);
  SPCR = _BV(SPIE) | _BV(SPE);
  SPDR = status;
  PCMSK0 = _BV(PCINT2);               // SS: a stop
  PCICR = _BV(PCIE0);
  READY_ON();
  sei();
}

void loop()
{
  static uint8_t done, aborts_seen;
  if (aborts != aborts_seen) {        // a stop: the main computer waits a millisecond after one
    aborts_seen = aborts;
    cli(); rtail = rhead; sei();
    READY_ON();
    need = got = 0; playing_text = false; mml.pend = 0;
    for (uint8_t v = 0; v < VOICES; v++) stop(vc[v]);
  }
  if (ticks != done) {
    done++;
    for (uint8_t v = 0; v < VOICES; v++) voice_ms(vc[v]);
  }
  for (uint8_t i = 0; i < 16 && command_step(); i++) {}
  update_status();
}
