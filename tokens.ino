// Tokens: crunch() turns keywords into one-byte tokens when a line is entered,
// untoken() spells them out again for LIST, EDIT, errors and saving.
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.

static bool is_token(unsigned char c) { return c >= TOK_KW && c < TOK_END; }

// The spelling of token t in PROGMEM, its last letter with 0x80 added.
static const unsigned char *tok_name(uint8_t t)
{
  uint8_t i = 0;
  while(t >= pgm_read_byte(&tok_base[i + 1])) i++;
  const unsigned char *p = (const unsigned char *)pgm_read_ptr(&tok_tables[i]);
  for(t -= pgm_read_byte(&tok_base[i]); t; t--)
    while(!(pgm_read_byte(p++) & 0x80));
  return p;
}

// Replace the keywords in the upper-cased line at p (up to NL) with tokens, in
// place. The longest word wins (TONE, not TO). Strings stay as typed, and so
// does the rest of the line after REM or DATA.
static void crunch(unsigned char *p)
{
  unsigned char *d = p, *start = p;
  while(*p != NL) {
    unsigned char c = *p;
    if(c == '"' || c == '\'') {                 // a string: copy it as it is
      *d++ = *p++;
      while(*p != NL && *p != c) *d++ = *p++;
      if(*p == c) *d++ = *p++;
      continue;
    }
    if(c == '$' && (d == start || d[-1] < 'A' || d[-1] > 'Z')) {   // hex number, not A$
      *d++ = *p++;
      while((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'F')) *d++ = *p++;
      continue;
    }
    if(c < 'A' || c > 'Z') { *d++ = *p++; continue; }

    uint8_t best = 0, best_len = 0;
    for(uint8_t i = 0; i < TOK_TABLES; i++) {
      const unsigned char *w = (const unsigned char *)pgm_read_ptr(&tok_tables[i]);
      uint8_t t = pgm_read_byte(&tok_base[i]);
      while(pgm_read_byte(w)) {
        uint8_t n = 0, k;
        while(1) {
          k = pgm_read_byte(w++);
          if(p[n] != (k & 0x7F)) break;
          n++;
          if(k & 0x80) {
            if(n > best_len) { best = t; best_len = n; }
            break;
          }
        }
        while(!(k & 0x80)) k = pgm_read_byte(w++);   // to the next word
        t++;
      }
    }
    if(best_len < 2) { *d++ = *p++; continue; }   // a variable (or ? and ')
    *d++ = best;
    p += best_len;
    if(best == TOK_REM || best == TOK_DATA)
      while(*p != NL) *d++ = *p++;
  }
  *d = NL;
}

static void outchar(unsigned char c);

// The text of the stored line at p (up to NL), with its keywords spelled out.
// mode 0 only counts; 1 prints it, with ^ in front of mark; 2 copies it to dst.
// Returns the number of characters.
static uint16_t untoken(const unsigned char *p, uint8_t mode, unsigned char *dst, const unsigned char *mark)
{
  uint16_t n = 0;
  unsigned char q = 0;       // inside a string: the quote it started with
  bool raw = false;          // after REM or DATA
  for(; *p != NL; p++) {
    if(mode == 1 && p == mark) outchar('^');
    unsigned char c = *p;
    if(!q && !raw && is_token(c)) {
      if(c == TOK_REM || c == TOK_DATA) raw = true;
      const unsigned char *w = tok_name(c);
      do {
        c = pgm_read_byte(w++);
        if(mode == 1) outchar(c & 0x7F);
        else if(mode == 2) *dst++ = c & 0x7F;
        n++;
      } while(!(c & 0x80));
      continue;
    }
    if(!raw) {
      if(q) { if(c == q) q = 0; }
      else if(c == '"' || c == '\'') q = c;
    }
    if(mode == 1) outchar(c);
    else if(mode == 2) *dst++ = c;
    n++;
  }
  if(mode == 1 && p == mark) outchar('^');
  return n;
}
