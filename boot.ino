// Start-up: setup(), the boot screen and banner, and the SETTINGS kept in EEPROM.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.

#ifdef ENABLE_EEPROM
static void settings_load() {
    if (EEPROM.read(SETTINGS_ADDR) != SETTINGS_MAGIC) return;
    uint8_t f = EEPROM.read(SETTINGS_ADDR + 1);
    uint8_t b = EEPROM.read(SETTINGS_ADDR + 2);
    uint8_t c = EEPROM.read(SETTINGS_ADDR + 3);
    uint8_t fl= EEPROM.read(SETTINGS_ADDR + 4);
    uint8_t h = EEPROM.read(SETTINGS_ADDR + 5);
    uint8_t v = EEPROM.read(SETTINGS_ADDR + 6);
    g_settings.font    = (f  < 4)  ? f  : 1;
    g_settings.blink   = (b  < 4)  ? b  : 1;
    g_settings.cursor  = (c  < 3)  ? c  : 0;
    g_settings.flags   = fl & (SETTINGS_FLAG_AUTORUN | SETTINGS_FLAG_BOOT_BEEP | SETTINGS_FLAG_LOGO);
    g_settings.h_start = (h  >= 8 && h  <= 20) ? h  : SETTINGS_DEFAULT_H;
    g_settings.v_start = (v  >= 10 && v <= 80)  ? v  : SETTINGS_DEFAULT_V;
}
static void settings_save() {
    EEPROM.update(SETTINGS_ADDR,     SETTINGS_MAGIC);
    EEPROM.update(SETTINGS_ADDR + 1, g_settings.font);
    EEPROM.update(SETTINGS_ADDR + 2, g_settings.blink);
    EEPROM.update(SETTINGS_ADDR + 3, g_settings.cursor);
    EEPROM.update(SETTINGS_ADDR + 4, g_settings.flags);
    EEPROM.update(SETTINGS_ADDR + 5, g_settings.h_start);
    EEPROM.update(SETTINGS_ADDR + 6, g_settings.v_start);
}
#else
static void settings_load() {}
static void settings_save() {}
#endif

static void settings_apply() {
    g_font_ptr = font_table[g_settings.font];
    g_font_w   = font_w_table[g_settings.font];
    g_font_h   = font_h_table[g_settings.font];
    if (!TV.screen) return;   // TVout isn't running (the card is the display): tv_start() applies them
    TV.select_font(g_font_ptr);
    TV.force_outstart(g_settings.h_start);   // these wait for the next frame
    TV.force_linestart(g_settings.v_start);
}

// A line of SETTINGS: "> " if it is the one selected, the label and the value (both in
// flash). Returns the column after it.
static uint8_t settings_row(uint8_t row, bool sel, const char *label, const char *val)
{
  uint8_t c = disp_text(0, row, sel ? PSTR("> ") : PSTR("  "));
  return disp_text(disp_text(c, row, label), row, val);
}

// Wait up to 10 s for a key, blinking "* PRESS ANY KEY *" at col, row of the screen in use.
static void splash_wait(uint8_t col, uint8_t row)
{
    unsigned long t0 = millis(), blink_t = millis();
    bool blink_on = true;
    while (!keyboard.available() && millis() - t0 < 10000UL) {
        if (millis() - blink_t >= 500UL) {
            blink_t = millis();
            blink_on = !blink_on;
            disp_text(col, row, blink_on ? PSTR("* PRESS ANY KEY *") : PSTR("                 "));
        }
    }
    if (keyboard.available()) keyboard.read();
}

// The logo screen on the colour card: the same picture as the TV's, in colour, on its
// 32 x 24 cells (a cell has one ink, so each part keeps to cells of its own).
static void boot_splash_card() {
    disp_clear();
    col_ink(11);
    scr_line(2, 2, 253, 2, 1); scr_line(253, 2, 253, 189, 1); scr_line(253, 189, 2, 189, 1); scr_line(2, 189, 2, 2, 1);
    delay(120);

    col_ink(14);
    disp_text(7, 1, PSTR("AVR BASIC COMPUTER"));
    col_ink(15);
    disp_text(8, 2, PSTR("1284 BASIC " kVersion));
    col_ink(11);
    scr_line(8, 28, 247, 28, 1);
    delay(100);

    // The chip: cells 10-21 across, rows 5-15 down, with ten pins a side
    col_ink(15);
    scr_line(80, 40, 175, 40, 1); scr_line(175, 40, 175, 127, 1); scr_line(175, 127, 80, 127, 1); scr_line(80, 127, 80, 40, 1);
    col_ink(7);
    for (uint8_t i = 0; i < 10; i++) {
        uint8_t py = 44 + i * 9;
        scr_line(64, py, 79, py, 1);
        scr_line(176, py, 191, py, 1);
    }
    delay(180);

    col_ink(15);
    scr_line(81, 84, 174, 84, 1);     // the die's quarters
    scr_line(128, 47, 128, 126, 1);
    scr_line(124, 40, 132, 40, 0);    // the pin-1 notch, cut into the top edge
    scr_line(124, 40, 124, 43, 1); scr_line(124, 43, 126, 45, 1); scr_line(126, 45, 130, 45, 1);
    scr_line(130, 45, 132, 43, 1); scr_line(132, 43, 132, 40, 1);
    col_ink(12); disp_text(12, 7, PSTR("ALU"));
    col_ink(10); disp_text(17, 7, PSTR("I/O"));
    col_ink(9);  disp_text(12, 13, PSTR("RAM"));
    col_ink(13); disp_text(17, 13, PSTR("SPI"));
    delay(150);

    col_ink(15);
    disp_text(10, 17, PSTR("ATMEGA 1284P"));
    col_ink(11);
    scr_line(8, 148, 247, 148, 1);
    col_ink(15);
    uint16_t free_bytes = basic_free();
    disp_text(disp_num(3, 19, free_bytes), 19, PSTR(" BYTES FREE"));
#ifdef ENABLE_EEPROM
    if (use_ecard && CARD_LOST) disp_text(3, 20, PSTR("NO MEMORY CARD"));
    else disp_text(disp_num(3, 20, use_ecard ? 8192 : (E2END + 1)), 20, PSTR(" BYTES EEPROM"));
#endif
    col_ink(11);
    scr_line(8, 172, 247, 172, 1);
    delay(100);

    col_ink(14);
    splash_wait(7, 22);
    col_ink(15);
    disp_clear();
}

static void boot_splash() {
    if (disp_card()) { boot_splash_card(); return; }
    TV.clear_screen();

    // Stage 1 — double border (bottom kept clear of CRT overscan region)
    TV.draw_rect(1, 1, 206, 208, WHITE);
    TV.draw_rect(4, 4, 200, 202, WHITE);
    delay(120);

    // Stage 2 — machine name in font8x8
    TV.select_font(font8x8);
    TV.set_cursor(68, 12);   // "AVR BASIC": 9×8=72px, centred
    TV.printPGM(PSTR("AVR BASIC"));
    TV.set_cursor(72, 22);   // "COMPUTER":  8×8=64px, centred
    TV.printPGM(PSTR("COMPUTER"));
    delay(80);

    // Stage 3 — subtitle + first rule
    TV.select_font(font6x8);
    TV.set_cursor(59, 34);   // "1284 BASIC vX.X" = 15×6=90px, centred
    TV.printPGM(PSTR("1284 BASIC " kVersion));
    TV.draw_line(8, 46, 199, 46, WHITE);
    delay(100);

    // Stage 4 — DIP chip body + 10 pins each side
    // Body occupies x=60..147 (88px), y=50..151 (102px)
    TV.draw_rect(60, 50, 88, 102, WHITE);
    for (uint8_t i = 0; i < 10; i++) {
        uint8_t py = 57 + i * 10;
        TV.draw_line( 40, py,  60, py,   WHITE);   // left pin
        TV.draw_line( 40, py-1, 40, py+1, WHITE);  // left tip
        TV.draw_line(148, py, 168, py,   WHITE);   // right pin
        TV.draw_line(168, py-1, 168, py+1, WHITE); // right tip
    }
    delay(180);

    // Stage 5 — internal die structure, pin-1 notch, quadrant labels
    TV.draw_line(60, 101, 147, 101, WHITE);  // horizontal divide
    TV.draw_line(104, 51, 104, 151, WHITE);  // vertical divide
    TV.draw_circle(104, 50, 4, BLACK, BLACK); // pin-1 notch at top centre

    TV.select_font(font4x6);
    TV.set_cursor(75,  72);  TV.printPGM(PSTR("ALU")); // top-left
    TV.set_cursor(119, 72);  TV.printPGM(PSTR("I/O")); // top-right
    TV.set_cursor(75,  123); TV.printPGM(PSTR("RAM")); // bottom-left
    TV.set_cursor(119, 123); TV.printPGM(PSTR("SPI")); // bottom-right
    delay(150);

    // Stage 6 — chip model label + system info
    TV.set_cursor(80, 156);   // "ATMEGA 1284P": 12×4=48px, centred
    TV.printPGM(PSTR("ATMEGA 1284P"));
    TV.draw_line(8, 164, 199, 164, WHITE);

    uint16_t free_bytes = basic_free();
    TV.set_cursor(20, 170);
    TV.print((int)free_bytes);
    TV.printPGM(PSTR(" BYTES FREE"));

#ifdef ENABLE_EEPROM
    TV.set_cursor(20, 178);
    if (use_ecard && CARD_LOST) TV.printPGM(PSTR("NO MEMORY CARD"));
    else {
      TV.print((int)(use_ecard ? 8192 : (E2END + 1)));
      TV.printPGM(PSTR(" BYTES EEPROM"));
    }
#endif
    TV.draw_line(8, 188, 199, 188, WHITE);
    delay(100);

    // Stage 7 — blinking footer; wait up to 10 s or any keypress
    unsigned long t0 = millis(), blink_t = millis();
    bool blink_on = true;
    while (!keyboard.available() && millis() - t0 < 10000UL) {
        if (millis() - blink_t >= 500UL) {
            blink_t = millis();
            blink_on = !blink_on;
            TV.set_cursor(70, 195);  // "* PRESS ANY KEY *": 17×4=68px, centred
            TV.printPGM(blink_on ? PSTR("* PRESS ANY KEY *")
                                 : PSTR("                 "));
        }
    }
    if (keyboard.available()) keyboard.read();

    TV.select_font(g_font_ptr);  // restore user font
    disp_clear();
}

// Print spaces so a line of len characters sits in the middle of the screen.
static void banner_indent(uint8_t len)
{
  uint8_t cols = disp_cols();
  for (uint8_t n = len < cols ? (cols - len) / 2 : 0; n; n--) outchar(' ');
}

static void banner_line(const unsigned char *msg)
{
  banner_indent(strlen_P((const char *)msg));
  printmsg(msg);
}

static uint8_t num_digits(uint16_t n)
{
  uint8_t d = 1;
  while (n >= 10) { n /= 10; d++; }
  return d;
}

// The power-on banner, in the style of an 80s home computer. Every line is
// centred and fits the narrowest font (font8x8, 25 columns).
static void print_welcome_setup()
{
  static const unsigned char wl_name[]   PROGMEM = "AVR BASIC COMPUTER " kVersion;
  static const unsigned char wl_ram[]    PROGMEM = "16K RAM SYSTEM";
  static const unsigned char wl_free[]   PROGMEM = " BYTES FREE";
  static const unsigned char wl_copy[]   PROGMEM = "(C) 2026 ALEX HIGGINS";
  static const unsigned char wl_credit[] PROGMEM = "BASED ON TINYBASIC PLUS";

  uint8_t cols = disp_cols();
  uint8_t name_len = strlen_P((const char *)wl_name);

  // "**** AVR BASIC COMPUTER V1.12 ****", with fewer stars if the line is narrow
  uint8_t stars = cols > name_len + 3 ? (cols - name_len - 3) / 2 : 0;   // leaves the last column free
  if (stars > 4) stars = 4;
  g_cur_x = 0; g_cur_y = 0;
  banner_indent(name_len + (stars ? 2 * stars + 2 : 0));
  for (uint8_t n = 0; n < stars; n++) outchar('*');
  if (stars) outchar(' ');
  printmsgNoNL(wl_name);
  if (stars) outchar(' ');
  for (uint8_t n = 0; n < stars; n++) outchar('*');
  line_terminator();
  line_terminator();

  // "16K RAM SYSTEM  5699 BYTES FREE", on two lines if it doesn't fit on one
  uint16_t free_bytes = basic_free();
  uint8_t ram_len  = strlen_P((const char *)wl_ram);
  uint8_t free_len = num_digits(free_bytes) + strlen_P((const char *)wl_free);
  if (ram_len + 2 + free_len < cols) {
    banner_indent(ram_len + 2 + free_len);
    printmsgNoNL(wl_ram);
    outchar(' '); outchar(' ');
  } else {
    banner_line(wl_ram);
    banner_indent(free_len);
  }
  printnum((int)free_bytes);
  printmsg(wl_free);
  line_terminator();

  banner_line(wl_copy);
  banner_line(wl_credit);
  line_terminator();
}

static void boot_beep()
{
#ifdef ENABLE_TONES
  if (g_settings.flags & SETTINGS_FLAG_BOOT_BEEP) {
    if (GPIOR0 & SND_FITTED) { snd_tone(880, 120); return; }   // the sound chip times it itself
    // One short chirp, like the BBC Micro. It is timed here: nothing stops a tone
    // during start-up, and on the colour card TVout's frame count isn't there either
    snd_on(880, 120);
    delay(120);
    TV.noTone();
  }
#endif
}

void setup()
{
  settings_load();
  settings_apply();          // font + H/V position from EEPROM
  // Video comes on first, so the banner is on screen within a moment of power-on: the
  // colour card's if it is there, or the TV's (TVout is started only then)
  bool card = disp_start();
  snd_find();                // the sound chip, if it is there
#ifdef ENABLE_EEPROM
  pinMode(9, INPUT);
  refresh_ecard();           // before the splash, which shows the EEPROM size
#endif

  bool logo = g_settings.flags & SETTINGS_FLAG_LOGO;
  if (!logo) {
    boot_beep();
    print_welcome_setup();   // the keyboard starts up behind the banner
  }

  // PS/2 BAT (power-on self-test) drives CLK during transmission; CLK idles high when done.
  // We wait for 50ms of continuous CLK-high so we never send 0xF4 mid-BAT (bus contention).
  // Hard ceiling of 2s covers slow keyboards and USB-PS/2 adapters (spec max is ~1s).
  delay(2000);
  {
    unsigned long t0 = millis(), last_low = millis();
    while (millis() - t0 < 2000) {
      if (!(PINB & (1 << PB0))) last_low = millis();  // CLK low: keyboard still transmitting
      if (millis() - last_low >= 50) break;            // 50ms of CLK idle: BAT done
    }
  }
  // Now attempt Enable Scanning (0xF4) up to 3 times.
  // Each attempt only runs while CLK is idle, so retries are clean.
  // ps2_host_send() turns interrupts off for about a millisecond, so the picture
  // may jump once here.
  g_keyboard_found = false;
  for (uint8_t attempt = 0; attempt < 3 && !g_keyboard_found; attempt++) {
    if (attempt) delay(100);
    g_keyboard_found = ps2_host_send(0xF4);
  }
  keyboard.begin();
  // The keyboard's bytes: taken in TVout's line interrupt on the TV, or as they come
  // when TVout isn't running (io.ino)
  if (card) UCSR0B |= _BV(RXCIE0);
  else TV.set_hbi_hook(USART_recieve);

  // A key held down at power-on: the TV is the display, though the card is there
  if (card && key_held()) {
    disp_text(0, disp_rows() - 1, PSTR("THE TV IS THE DISPLAY"));
    tv_start();
    if (!logo) print_welcome_setup();
  }

  if (logo) {                // the logo screen waits for a key, so it needs the keyboard
    boot_beep();
    boot_splash();
    print_welcome_setup();
  }

#ifdef ENABLE_EEPROM
  if (g_settings.flags & SETTINGS_FLAG_AUTORUN) {
    // Autorun always loads slot 0
    uint8_t sc = ee_slot_count();
    int ss = ee_slot_size(sc);
    if (ee_read(0) >= '0' && ee_read(0) <= '9') {
      program_end = program_start;
      inStream  = kStreamEEProm;
      eepos     = 0;
      eepos_end = ss;
      inhibitOutput = true;
      runAfterLoad  = true;
    }
  }
#endif
}
