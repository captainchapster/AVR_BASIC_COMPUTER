// Saving: EEPROM slots (internal or the memory card), filenames, and the SD card.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.

// returns 1 if the character is valid in a filename
static int isValidFnChar( char c )
{
  if( c >= '0' && c <= '9' ) return 1; // number
  if( c >= 'A' && c <= 'Z' ) return 1; // LETTER
  if( c >= 'a' && c <= 'z' ) return 1; // letter (for completeness)
  if( c == '_' ) return 1;
  if( c == '+' ) return 1;
  if( c == '.' ) return 1;
  if( c == '~' ) return 1;  // Window~1.txt

  return 0;
}

// Copy the (optionally quoted) 8.3 filename at txtpos into a buffer.
// Returns NULL if there isn't one or it is too long.
char * filenameWord(void)
{
  static char name[13];
  uint8_t n = 0;

  // A name typed without quotes may hold keywords (ORBIT.BAS starts with OR),
  // which are tokens by now: spell them out again.
  while( *txtpos != NL && !isValidFnChar( *txtpos ) && !is_token( *txtpos )) txtpos++;
  while( isValidFnChar( *txtpos ) || is_token( *txtpos ))
  {
    if( is_token( *txtpos )) {
      const unsigned char *w = tok_name( *txtpos++ );
      unsigned char c;
      do {
        c = pgm_read_byte( w++ );
        if( n == sizeof(name) - 1 ) return NULL;
        name[n++] = c & 0x7F;
      } while( !(c & 0x80) );
      continue;
    }
    if( n == sizeof(name) - 1 ) return NULL;
    name[n++] = *txtpos++;
  }
  name[n] = '\0';
  return n ? name : NULL;
}

#ifdef ENABLE_EEPROM
// Pin 9 (MEM_SELECT) high says to use the memory card, but it stays high when
// the card is pulled out. Then the bus reads back nothing: MEM showed noise for
// the slots, and a save waited for ever for a write to finish. So the card has
// to prove it is there (card_answers), and a write gives up if it stops answering.
// A missing card is marked in bit 0 of GPIOR0, a spare register of the chip (so
// it takes no RAM): nothing more is written to it, and it reads as empty, until
// the next EEPROM command looks again. The command then stops with NO MEMORY CARD.

static uint8_t card_cmd(uint8_t cmd, bool reply) {
  digitalWrite(SLAVESELECT, LOW);
  SPI.transfer(cmd);
  uint8_t v = reply ? SPI.transfer(0xFF) : 0;
  digitalWrite(SLAVESELECT, HIGH);
  return v;
}
// Allow a write, and check the status register says so (WEL, bit 1), with no
// write in progress and the bits that always read 0 clear. An empty socket
// reads the same every time, so it can't pass this and card_answers too.
static bool card_wren() {
  card_cmd(WREN, false);
  return (card_cmd(RDSR, true) & 0x73) == 0x02;
}
static bool card_answers() {
  if (!card_wren()) return false;
  card_cmd(WRDI, false);
  return (card_cmd(RDSR, true) & 0x73) == 0x00;
}

// Re-read pin 9 and, if it selects the card, check the card is there.
// Called before every EEPROM command, so cards can be swapped at any time.
// Returns false if the card is selected but doesn't answer.
static bool refresh_ecard() {
  use_ecard = (digitalRead(9) == HIGH);
  GPIOR0 &= ~1;
  if (!use_ecard) return true;
  disk1.setup();
  PORTB |= _BV(PB6);   // pull-up on MISO, so an empty socket reads 0xFF and not noise
  if (card_answers()) return true;
  GPIOR0 |= 1;
  return false;
}
// True if the card stopped answering since refresh_ecard(): what was written is lost.
static bool ee_failed() {
  return use_ecard && CARD_LOST;
}

// Write up to a page (32 bytes, not crossing a page boundary) to the card.
// A write takes 5 ms at most: one still busy after 20 ms means the card is gone.
static void card_write(long addr, const uint8_t *src, uint8_t n) {
  if (CARD_LOST) return;
  if (!card_wren()) { GPIOR0 |= 1; return; }
  digitalWrite(SLAVESELECT, LOW);
  SPI.transfer(WRITE);
  SPI.transfer((uint8_t)(addr >> 8));
  SPI.transfer((uint8_t)addr);
  while (n--) SPI.transfer(*src++);
  digitalWrite(SLAVESELECT, HIGH);
  unsigned long t0 = millis();
  while (card_cmd(RDSR, true) & 1)
    if (millis() - t0 > 20) { GPIOR0 |= 1; return; }
}

static uint8_t ee_read(long addr) {
  if (use_ecard) return CARD_LOST ? 0xFF : disk1.read_byte(addr);
  return EEPROM.read((int)addr);
}
static void ee_write(long addr, uint8_t v) {
  if (use_ecard) card_write(addr, &v, 1);
  else           EEPROM.update((int)addr, v);  // skips unchanged bytes: faster, less wear
}
// Write n bytes, a 32-byte page at a time, skipping pages that already hold them.
// The memory card writes a whole page in one go; the internal EEPROM a byte at a time.
static void ee_write_block(long addr, const unsigned char *src, uint16_t n) {
  while (n) {
    uint16_t chunk = 32 - (uint16_t)(addr & 31);
    if (chunk > n) chunk = n;
    uint16_t i = 0;
    while (i < chunk && ee_read(addr + i) == src[i]) i++;
    if (i < chunk) {
      if (use_ecard) card_write(addr, src, (uint8_t)chunk);
      else for (i = 0; i < chunk; i++) EEPROM.update((int)(addr + i), src[i]);
    }
    addr += chunk; src += chunk; n -= chunk;
  }
}
// One item of an EWRITE/EREAD list: A() an array, A$ a string, A a number.
// Returns where its bytes are in RAM, or NULL with the error set.
static unsigned char *data_item(uint16_t *len) {
  ignore_blanks();
  if (*txtpos < 'A' || *txtpos > 'Z') { fail(ERR_SYNTAX); return NULL; }
  unsigned char v = *txtpos++;
  if (*txtpos == '$') {
    txtpos++;
    *len = STRING_SIZE;
    return string_begin + (v - 'A') * STRING_SIZE;
  }
  if (*txtpos == '(') {
    txtpos++;
    ignore_blanks();
    if (*txtpos != ')') { fail(ERR_SYNTAX); return NULL; }
    txtpos++;
    for (uint8_t i = 0; i < num_arrays; i++)
      if (array_tab[i].name == v) { *len = array_tab[i].size * 2; return array_tab[i].data; }
    fail(ERR_NODIM);
    return NULL;
  }
  *len = VAR_SIZE;
  return variables_begin + (v - 'A') * VAR_SIZE;
}
static int ee_data_area() {
  return use_ecard ? EE_EXT_DATA : EE_INT_DATA;
}
static uint8_t ee_slot_count() {
  int h = ee_data_area();
  if (ee_read(h) != EE_MAGIC) return 1;
  uint8_t sc = ee_read(h + 1);
  return (sc >= 1) ? sc : 1;
}
static int ee_slot_size(uint8_t sc) {
  return ee_data_area() / sc;
}
// Returns bytes occupied in a slot (0 = empty).
static int ee_slot_used(int slot, int ss) {
  long base = (long)slot * ss;
  uint8_t first = ee_read(base);
  if (first == 0x00 || first == 0xFF) return 0;
  if (first == EE_DATA_MARK) {
    long n = 3 + ee_read(base + 1) + 256L * ee_read(base + 2);
    return n < ss ? (int)n : ss;
  }
  for (int i = 1; i < ss; i++) {
    if (ee_read(base + i) == 0x00) return i;
  }
  return ss;
}
// Count bytes ESAVE would write for the current in-RAM program (including null terminator).
// Line numbers are stored in binary and keywords as tokens; both are saved as text.
static int count_save_bytes() {
  int total = 0;
  unsigned char *line = program_start;
  while (line != program_end) {
    LINENUM n = *((LINENUM *)line);
    int digits = 1;
    LINENUM tmp = n / 10;
    while (tmp) { digits++; tmp /= 10; }
    // record layout: [LINENUM:2][len:1][content bytes][NL]
    int content_len = untoken(line + sizeof(LINENUM) + 1, 0, NULL, NULL);
    total += digits + 1 + content_len + 2;  // num + space + content + NL+CR
    line += line[sizeof(LINENUM)];
  }
  return total + 1;  // +1 for explicit null terminator written after the program
}
#endif

/***********************************************************/
/* SD Card helpers */

#ifdef ENABLE_FILEIO

static int initSD( void )
{
  // Always re-initialise, so cards can be swapped at any time
  pinMode(kSD_CS, OUTPUT);

  if( !SD.begin( kSD_CS )) {
    fail(ERR_CARD);
    return kSD_Fail;
  }

  return kSD_OK;
}
#endif

#ifdef ENABLE_FILEIO
void cmd_Files( void )
{
  if( !initSD() ) return;
  File dir = SD.open( "/" );
  dir.seek(0);

  while( true ) {
    File entry = dir.openNextFile();
    if( !entry ) {
      entry.close();
      break;
    }

    if( breakcheck() ) {
      entry.close();
      break;
    }

    // common header
    printmsgNoNL( indentmsg );
    for( const char *n = entry.name(); *n; n++ ) outchar( *n );  // RAM, not PROGMEM
    if( entry.isDirectory() ) {
      printmsgNoNL( slashmsg );
    }

    if( entry.isDirectory() ) {
      // directory ending
      for( int i=strlen( entry.name()) ; i<16 ; i++ ) {
        printmsgNoNL( spacemsg );
      }
      printmsgNoNL( dirextmsg );
    }
    else {
      // file ending
      for( int i=strlen( entry.name()) ; i<17 ; i++ ) {
        printmsgNoNL( spacemsg );
      }
      printUnum( entry.size() );
    }
    line_terminator();
    entry.close();
  }
  dir.close();
}
#endif
