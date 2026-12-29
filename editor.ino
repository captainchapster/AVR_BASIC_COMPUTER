// The cursor and the line editor: getln() edits a line that may wrap over
// several rows and scroll.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.

// Show or hide the cursor. It inverts the pixels it covers, so calling this a
// second time restores whatever character is underneath.
static void cursor_toggle(void) {
    disp_flip(g_settings.cursor);   // 0 UNDER, 1 BLOCK, 2 BAR
}

// ---- Line editor -----------------------------------------------------------
// The line being typed starts at column ln_col of row ln_y, and may cover several
// rows. ln_y moves up whenever the screen scrolls, and may go above the top.
static uint8_t ln_col;
static int     ln_y;

// Put the text cursor on character i of the line, scrolling if it is off screen.
static void ln_goto(uint8_t i) {
    uint8_t cols = disp_cols();
    uint16_t cell = (uint16_t)ln_col + i;
    int y = ln_y + (int)(cell / cols);
    while (y >= disp_rows()) {
        disp_scroll();
        ln_y--;
        y--;
    }
    disp_at(cell % cols, y);
}

// Redraw characters from..len-1, then blank the ones up to old_len.
static void ln_draw(const unsigned char *buf, uint8_t from, uint8_t len, uint8_t old_len) {
    for (uint8_t i = from; i < len || i < old_len; i++) {
        char c = i < len ? buf[i] : ' ';
        if (c >= 'a' && c <= 'z') c -= 32;
        ln_goto(i);
        con_putc(c);
    }
}

// How many characters fit in a line at buf.
static uint8_t line_room(unsigned char *buf) {
    int room = (arrays_top - 2) - buf;   // leave a spare byte so the line can be shuffled
    if (room < 0) return 0;
    return room > LINE_MAX_LEN ? LINE_MAX_LEN : room;
}

/***************************************************************************/
// Read a line into buf, leaving txtpos on its terminating NL. The first len
// characters of buf are offered for editing (EDIT).
// Returns false if ESC was pressed and allow_break is set (INPUT).
static bool getln(char prompt, unsigned char *buf, bool allow_break, uint8_t len)
{
  const uint8_t room = line_room(buf);
  if(prompt) outchar(prompt);

  if(inStream != kStreamSerial) {    // loading a program
    while(1) {
      unsigned char c = inchar();
      if(c == NL || c == CR) break;
      if(len < room && (c >= ' ' || c == TAB)) buf[len++] = c;
    }
    line_terminator();
    txtpos = buf + len;
    *txtpos = NL;
    return true;
  }

  static const uint16_t blink_rate_table[4] = { 250, 500, 1000, 0 };
  const uint16_t blink_interval = blink_rate_table[g_settings.blink];
  uint8_t pos = len;

  ln_col = g_cur_x;
  ln_y = g_cur_y;
  ln_draw(buf, 0, len, 0);
  bool card = disp_card();

  while(1)
  {
    unsigned char c;
    if(disp_card() != card) {   // the colour card stopped answering: the line again, on a clear TV
      card = disp_card();
      disp_clear();
      disp_text(0, 0, PSTR("COLOUR CARD LOST"));
      ln_col = 0; ln_y = 1;
      ln_draw(buf, 0, len, 0);
    }
    ln_goto(pos);

    if(!kq_count && !esc_pending && !keyboard.available()) {
      bool cur_on = true;     // visible straight away, so it can be followed while moving
      unsigned long blink_ms = millis();
      cursor_toggle();
      while(!keyboard.available()) {
        snd_check();
        if(blink_interval > 0 && millis() - blink_ms >= blink_interval) {
          blink_ms = millis();
          cur_on = !cur_on;
          cursor_toggle();
        }
      }
      if(cur_on) cursor_toggle();
    }
    // keys queued while a program ran come first, then the keyboard
    if(esc_pending) { esc_pending = false; c = KEY_ESC; }
    else if(kq_count) c = kq_pop();
    else c = kb_read();

    switch(c)
    {
    case CR:
      if (len > 0) {
        if (len <= HISTORY_LEN) {   // a longer line would come back cut short
          memcpy(history_buf, buf, len);
          history_len = len;
        }
        ln_goto(len - 1);   // the cursor may be anywhere in the line
      }
      line_terminator();
      txtpos = buf + len;
      *txtpos = NL;
      return true;
    case KEY_LEFT:
      if(pos > 0) pos--;
      break;
    case KEY_RIGHT:
      if(pos < len) pos++;
      break;
    case KEY_UP:
    case KEY_ESC:   // clear the line
      {
        if(c == KEY_ESC && allow_break) return false;
        uint8_t old = len;
        if(c == KEY_ESC) len = 0;
        else {
          if(history_len == 0 || history_len > room) break;
          len = history_len;
          memcpy(buf, history_buf, len);
        }
        ln_draw(buf, 0, len, old);
        pos = len;
      }
      break;
    case CTRLH:
      if(pos == 0) break;
      pos--;
      len--;
      memmove(buf + pos, buf + pos + 1, len - pos);
      ln_draw(buf, pos, len, len + 1);
      break;
    default:
      if(c < ' ') break;    // unrecognised key, or the down arrow (NL)
      if(len >= room) {
        outchar(BELL);
        break;
      }
      memmove(buf + pos + 1, buf + pos, len - pos);
      buf[pos] = c;
      len++;
      ln_draw(buf, pos, len, 0);
      pos++;
    }
  }
}
