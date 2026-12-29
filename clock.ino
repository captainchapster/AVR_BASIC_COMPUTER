// The Rev 2 board's DS1307 clock chip on I2C (PC0 SCL, PC1 SDA): TIME and DATE set it,
// TIME$, DATE$ and HOUR() to YEAR() read it. Its coin cell keeps it going while the
// computer is off.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.
//
// The chip's TWI unit is driven here directly and polled, so nothing is kept in RAM:
// Arduino's Wire library would take about 130 bytes of buffers from BASIC. A board with no
// clock chip (Rev 1) answers nothing: TIME$ and DATE$ are "", HOUR() and the others are -1,
// and TIME and DATE stop with NO CLOCK. So a program can tell, and ask for the time instead.

#define RTC_ADDR 0xD0   // the DS1307's address, 0x68, as the first byte of a transfer

// One step of the TWI unit (a START, or a byte and its ACK). Returns its status, or 0 if it
// didn't finish: a step takes 90 us at 100 kHz, and this gives up after about 2 ms.
static uint8_t twi_step(uint8_t cr)
{
  TWCR = cr | _BV(TWINT) | _BV(TWEN);
  for (uint16_t n = 5000; !(TWCR & _BV(TWINT)); )
    if (!--n) return 0;
  return TWSR & 0xF8;
}

// STOP, then hand the pins back
static void twi_end(void)
{
  TWCR = _BV(TWINT) | _BV(TWEN) | _BV(TWSTO);
  for (uint8_t n = 200; (TWCR & _BV(TWSTO)) && --n; ) ;
  TWCR = 0;
}

// START, the chip's address and the register to begin at. True if the chip answered.
static bool rtc_start(uint8_t reg)
{
  PORTC |= 0x03;    // pull-ups on PC0 and PC1, so a board without the chip reads high, not floating
  TWSR = 0;
  TWBR = 72;        // 100 kHz at 16 MHz, the DS1307's top speed
  if (twi_step(_BV(TWSTA)) != 0x08) return false;
  TWDR = RTC_ADDR;
  if (twi_step(0) != 0x18) return false;
  TWDR = reg;
  return twi_step(0) == 0x28;
}

// The time and date, in binary: t[0] seconds, 1 minutes, 2 hours (0-23), 3 the chip's day
// of the week, 4 the date, 5 the month, 6 the year (0-99). False if there is no clock.
static bool rtc_read(uint8_t *t)
{
  static const uint8_t mask[7] PROGMEM = { 0x7F, 0x7F, 0x3F, 0x07, 0x3F, 0x1F, 0xFF };
  bool ok = rtc_start(0) && twi_step(_BV(TWSTA)) == 0x10;   // a repeated START, to read
  if (ok) { TWDR = RTC_ADDR | 1; ok = twi_step(0) == 0x40; }
  for (uint8_t i = 0; ok && i < 7; i++) {
    ok = twi_step(i < 6 ? _BV(TWEA) : 0) == (i < 6 ? 0x50 : 0x58);   // no ACK after the last
    t[i] = TWDR;
  }
  twi_end();
  if (!ok) return false;
  uint8_t h = t[2];
  for (uint8_t i = 0; i < 7; i++) {
    uint8_t v = t[i] & pgm_read_byte(&mask[i]);
    t[i] = (v >> 4) * 10 + (v & 15);
  }
  if (h & 0x40)     // set in 12-hour form by something else: 12 AM is 0, 12 PM 12
    t[2] = ((h >> 4 & 1) * 10 + (h & 15)) % 12 + ((h & 0x20) ? 12 : 0);
  return true;
}

// Write the seven registers, in 24-hour form and with the clock running
static bool rtc_write(const uint8_t *t)
{
  bool ok = rtc_start(0);
  for (uint8_t i = 0; ok && i < 7; i++) {
    TWDR = (t[i] / 10) << 4 | t[i] % 10;
    ok = twi_step(0) == 0x28;
  }
  twi_end();
  return ok;
}

// 0 for Sunday. Tomohiko Sakamoto's method.
static uint8_t weekday(uint16_t y, uint8_t m, uint8_t d)
{
  static const uint8_t k[12] PROGMEM = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
  if (m < 3) y--;
  return (y + y / 4 - y / 100 + y / 400 + pgm_read_byte(&k[m - 1]) + d) % 7;
}

static uint8_t month_days(uint8_t m, uint16_t y)   // for 2000-2099, every fourth year is a leap year
{
  if (m == 2) return y % 4 ? 28 : 29;
  return 30 + ((m + (m >> 3)) & 1);
}

// TIME h,m[,s] and DATE d,m,y. False on an error, which it records itself unless it is a
// syntax error.
static bool clock_stmt(bool date)
{
  short int v[3] = { 0, 0, 0 };
  uint8_t n = 0;
  expression_error = 0;
  while (1) {
    v[n++] = expression();
    if (expression_error) return false;
    ignore_blanks();
    if (n == 3 || *txtpos != ',') break;
    txtpos++;
  }
  if (!at_eol() || n < (date ? 3 : 2)) return false;
  uint8_t t[7];
  if (!rtc_read(t)) { fail(ERR_NOCLOCK); return false; }
  // a clock that was never set holds anything: keep only what makes sense
  if (t[5] < 1 || t[5] > 12 || t[6] > 99 || t[4] < 1 || t[4] > month_days(t[5], t[6])) { t[4] = t[5] = 1; t[6] = 0; }
  if (t[2] > 23 || t[1] > 59 || t[0] > 59) t[0] = t[1] = t[2] = 0;
  if (date) {
    if (v[1] < 1 || v[1] > 12 || v[2] < 2000 || v[2] > 2099 || v[0] < 1 || v[0] > month_days(v[1], v[2])) {
      fail(ERR_VALUE); return false;
    }
    t[4] = v[0]; t[5] = v[1]; t[6] = v[2] - 2000;
  } else {
    if ((unsigned short)v[0] > 23 || (unsigned short)v[1] > 59 || (unsigned short)v[2] > 59) {
      fail(ERR_VALUE); return false;
    }
    t[2] = v[0]; t[1] = v[1]; t[0] = v[2];
  }
  t[3] = weekday(2000 + t[6], t[5], t[4]) + 1;   // the chip counts 1-7
  if (!rtc_write(t)) { fail(ERR_NOCLOCK); return false; }
  return true;
}

static char *put2(char *p, uint8_t v)
{
  *p++ = '0' + v / 10;
  *p++ = '0' + v % 10;
  return p;
}

// TIME$ ("12:34:56") or DATE$ ("TUE 29 DEC 2026") into dest; "" with no clock
static void clock_str(unsigned char *dest, bool date)
{
  static const char names[] PROGMEM = "SUNMONTUEWEDTHUFRISATJANFEBMARAPRMAYJUNJULAUGSEPOCTNOVDEC";
  uint8_t t[7];
  char *p = (char *)dest;
  if (rtc_read(t)) {
    if (date) {
      if (t[5] < 1 || t[5] > 12) t[5] = 1;
      memcpy_P(p, names + 3 * weekday(2000 + t[6], t[5], t[4]), 3);   // the day from the date
      p[3] = ' ';
      p = put2(p + 4, t[4]);
      *p++ = ' ';
      memcpy_P(p, names + 3 * (6 + t[5]), 3);
      p[3] = ' '; p[4] = '2'; p[5] = '0';
      p = put2(p + 6, t[6]);
    } else {
      p = put2(p, t[2]); *p++ = ':';
      p = put2(p, t[1]); *p++ = ':';
      p = put2(p, t[0]);
    }
  }
  *p = '\0';
}

// HOUR() MINUTE() SECOND() DAY() MONTH() YEAR(), for which = 0-5; -1 with no clock
static short int clock_value(uint8_t which)
{
  static const uint8_t reg[6] PROGMEM = { 2, 1, 0, 4, 5, 6 };
  uint8_t t[7];
  if (!rtc_read(t)) return -1;
  uint8_t v = t[pgm_read_byte(&reg[which])];
  return which == 5 ? 2000 + v : v;
}
