// The expression evaluators: numbers (expression() down to expr4()) and
// strings (str_expr(), str_term()).
// Part of AVR_BASIC_COMPUTER: the Arduino tools join every .ino file onto the
// main one, so the interpreter's variables and functions are all in scope.

static short int sin_deg(short int d) {
    d = d % 360; if(d < 0) d += 360;
    if(d <= 90)  return  (short int)pgm_read_byte(&sin_table[d]);
    if(d <= 180) return  (short int)pgm_read_byte(&sin_table[180 - d]);
    if(d <= 270) return -(short int)pgm_read_byte(&sin_table[d - 180]);
                 return -(short int)pgm_read_byte(&sin_table[360 - d]);
}

// Nested expressions recurse on the C stack, which is only about 2 KB here.
// The evaluators give up with an error when less than this is left.
#define STACK_RESERVE 400
#ifdef __AVR__
static int stack_free(void) {
    extern char *__brkval, __heap_start;   // the top of the heap, if anything was taken from it
    char here;
    return &here - (__brkval ? __brkval : &__heap_start);
}
#endif

// True if a string expression starts at txtpos: a literal, A$, or LEFT$( etc.
static bool at_string(void) {
    ignore_blanks();
    if(*txtpos == '"' || *txtpos == '\'') return true;
    if(*txtpos >= TOK_STRF && *txtpos < TOK_STRF + STRFUNC_UNKNOWN) return true;
    unsigned char *p = txtpos;
    while(*p >= 'A' && *p <= 'Z') p++;
    return p != txtpos && *p == '$';
}

// Skip blanks and the expected character; false if something else is there.
static bool expect(unsigned char c) {
    ignore_blanks();
    if(*txtpos != c) return false;
    txtpos++;
    return true;
}

static bool str_expr(unsigned char *dest);

// Parse one string term into dest (STRING_SIZE bytes): a literal, a variable or
// a string function. Functions build their result in place in dest.
static bool str_term(unsigned char *dest) {
    if(!at_string()) { fail(ERR_STRING); return false; }
    if(*txtpos == '"' || *txtpos == '\'') {
        unsigned char q = *txtpos++;
        uint8_t i = 0;
        while(*txtpos != q && *txtpos != NL && i < STRING_SIZE - 1)
            dest[i++] = *txtpos++;
        dest[i] = '\0';
        while(*txtpos != q && *txtpos != NL) txtpos++;  // drop anything past 32 chars
        if(*txtpos == q) txtpos++;
        return true;
    }
    if(txtpos[1] == '$') {
        strcpy((char *)dest, (char *)(string_begin + (txtpos[0] - 'A') * STRING_SIZE));
        txtpos += 2;
        return true;
    }

    scantable(strfunc_tab);
    unsigned char f = table_index;
    if(f == STRFUNC_UNKNOWN) { fail(ERR_FUNCTION); return false; }
    if(f == STRFUNC_TIME || f == STRFUNC_DATE) {   // TIME$ and DATE$, with or without ()
        if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
        clock_str(dest, f == STRFUNC_DATE);
        return true;
    }
    if(!expect('(')) return false;

    if(f == STRFUNC_CHR || f == STRFUNC_STR) {
        short int n = expression();
        if(expression_error || !expect(')')) return false;
        if(f == STRFUNC_STR)
            itoa(n, (char *)dest, 10);
        else {
            if(n < 0 || n > 255) { fail(ERR_VALUE); return false; }
            dest[0] = n;
            dest[1] = '\0';
        }
        return true;
    }

    // LEFT$(s,n)  RIGHT$(s,n)  MID$(s,start[,n]) - start counts from 1
    if(!str_expr(dest) || !expect(',')) return false;
    short int n = expression();
    if(n < 0) fail(ERR_VALUE);
    if(expression_error) return false;
    short int len = strlen((char *)dest), from = 0;
    if(f == STRFUNC_MID) {
        if(n == 0) { fail(ERR_VALUE); return false; }
        from = n - 1;
        n = STRING_SIZE;
        ignore_blanks();
        if(*txtpos == ',') {
            txtpos++;
            n = expression();
            if(n < 0) fail(ERR_VALUE);
            if(expression_error) return false;
        }
    } else if(f == STRFUNC_RIGHT && n < len)
        from = len - n;
    if(!expect(')')) return false;
    if(from > len) from = len;
    if(n > len - from) n = len - from;
    memmove(dest, dest + from, n);
    dest[n] = '\0';
    return true;
}

// Parse a string expression, term [+ term ...], into dest (STRING_SIZE bytes).
// Advances txtpos past it. Results longer than 32 characters are cut.
static bool str_expr(unsigned char *dest) {
    if(stack_free() < STACK_RESERVE) { fail(ERR_NEST); return false; }
    if(!str_term(dest)) return false;
    ignore_blanks();
    while(*txtpos == '+') {
        unsigned char part[STRING_SIZE];
        txtpos++;
        if(!str_term(part)) return false;
        uint8_t len = strlen((char *)dest);
        strncpy((char *)dest + len, (char *)part, STRING_SIZE - 1 - len);
        dest[STRING_SIZE - 1] = '\0';
        ignore_blanks();
    }
    return true;
}

// Evaluate into a temporary first, so A$ = B$ + A$ works and an error leaves
// the variable unchanged.
static bool str_assign(unsigned char *var) {
    unsigned char tmp[STRING_SIZE];
    if(!str_expr(tmp)) return false;
    ignore_blanks();
    if(!at_eol()) return false;
    memcpy(var, tmp, STRING_SIZE);
    return true;
}

// PRINT a string expression. Terms go straight to the screen, so literals (and
// the whole result) may be longer than 32 characters.
static bool str_print(void) {
    unsigned char tmp[STRING_SIZE];
    do {
        ignore_blanks();
        if(*txtpos == '"' || *txtpos == '\'') {
            if(!print_quoted_string()) return false;
        } else {
            if(!str_term(tmp)) return false;
            for(unsigned char *s = tmp; *s; s++) outchar(*s);
        }
        ignore_blanks();
    } while(*txtpos == '+' && txtpos++);
    return true;
}

// LEN(s), ASC(s), VAL(s): the functions that turn a string into a number.
__attribute__((noinline)) static short int str_to_num(unsigned char f) {
    unsigned char tmp[STRING_SIZE];
    if(!expect('(') || !str_expr(tmp) || !expect(')')) {
        fail(ERR_SYNTAX);
        return 0;
    }
    if(f == FUNC_LEN) return strlen((char *)tmp);
    if(f == FUNC_ASC) return tmp[0];
    return atoi((char *)tmp);
}

// string relop string: 1 or 0
__attribute__((noinline)) static short int str_compare(void) {
    unsigned char a[STRING_SIZE], b[STRING_SIZE];
    if(str_expr(a)) {
        scantable(relop_tab);
        unsigned char relop = table_index;
        if(relop == RELOP_UNKNOWN)
            fail(*txtpos == NL || *txtpos == ':' ? ERR_NUMBER : ERR_SYNTAX);  // a string on its own
        else if(str_expr(b)) {
            int cmp = strcmp((char *)a, (char *)b);
            switch(relop) {
            case RELOP_EQ: return cmp == 0;
            case RELOP_LT: return cmp <  0;
            case RELOP_GT: return cmp >  0;
            case RELOP_LE: return cmp <= 0;
            case RELOP_GE: return cmp >= 0;
            default:       return cmp != 0;
            }
        }
    }
    fail(ERR_SYNTAX);
    return 0;
}

/***************************************************************************/
static short int expr4(void)
{
  ignore_blanks();

  if( *txtpos == '-' ) {
    bool neg = false;
    while( *txtpos == '-' ) {   // a loop, so a run of them can't exhaust the stack
      neg = !neg;
      txtpos++;
      ignore_blanks();
    }
    short int v = expr4();
    return neg ? -v : v;
  }

  if(at_string()) {
    fail(ERR_NUMBER);
    return 0;
  }

  if(*txtpos == '$')
  {
    short int a = 0;
    txtpos++;
    while(1) {
      if(*txtpos >= '0' && *txtpos <= '9') a = a*16 + (*txtpos - '0');
      else if(*txtpos >= 'A' && *txtpos <= 'F') a = a*16 + (*txtpos - 'A' + 10);
      else break;
      txtpos++;
    }
    return a;
  }

  if(*txtpos >= '0' && *txtpos <= '9')
  {
    // 32768-65535 wrap to negative, so that 40000 works as a line number
    unsigned short a = 0;
    do 	{
      if(a > 6553 || (a == 6553 && *txtpos > '5')) fail(ERR_BIG);
      a = a*10 + *txtpos - '0';
      txtpos++;
    }
    while(*txtpos >= '0' && *txtpos <= '9');
    return a;
  }

  // Is it a function or variable reference?
  if((txtpos[0] >= 'A' && txtpos[0] <= 'Z') || is_token(txtpos[0]))
  {
    short int a;
    // Is it a variable or array reference (single alpha, possibly followed by '(')
    if(txtpos[0] <= 'Z' && (txtpos[1] < 'A' || txtpos[1] > 'Z'))
    {
      unsigned char vname = *txtpos++;
      if(*txtpos == '(') {
        // array element read: A(idx)
        txtpos++;
        short int idx = expression();
        if(expression_error || *txtpos != ')') goto expr4_error;
        txtpos++;
        short int *elem = array_ptr(vname, idx);
        if(!elem) goto expr4_error;
        return *elem;
      }
      return ((short int *)variables_begin)[vname - 'A'];
    }

    // Is it a function with a single parameter
    scantable(func_tab);
    if(table_index == FUNC_UNKNOWN) {
      unsigned char *p = txtpos;
      while(*p >= 'A' && *p <= 'Z') p++;
      if(*p == '(') fail(ERR_FUNCTION);
      goto expr4_error;
    }

    unsigned char f = table_index;

    // Zero-argument functions — handle before the '(' check
    if(f == FUNC_INKEY) {
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      kq_drain();
      if(esc_pending) return 0;   // left for breakcheck, so ESC always stops the program
      int k = kq_pop();
      return k < 0 ? 0 : (short int)k;
    }
    if(f == FUNC_MILLIS) {
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      return (short int)millis();
    }
    if(f == FUNC_SCRW) {
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      return disp_cols();
    }
    if(f == FUNC_SCRH) {
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      return disp_rows();
    }
    if(f == FUNC_PIXW || f == FUNC_PIXH) {   // in pixels: 208 x 224 on the TV, 256 x 192 on the card
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      return f == FUNC_PIXW ? disp_w() : disp_h();
    }
    if(f >= FUNC_HOUR && f <= FUNC_YEAR) {   // the clock chip: -1 without one
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      return clock_value(f - FUNC_HOUR);
    }
#ifdef ENABLE_EEPROM
    if(f == FUNC_ESIZE) {    // bytes in each EEPROM slot
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      if(!refresh_ecard()) { fail(ERR_NOCARD); return 0; }
      return (short int)ee_slot_size(ee_slot_count());
    }
#endif

    if(f == FUNC_POINT) {    // POINT(x, y): 1 if the pixel is lit, 0 if not or off the screen
      if(!expect('(')) goto expr4_error;
      short int x = expression();
      if(!expect(',')) goto expr4_error;
      short int y = expression();
      if(!expect(')')) goto expr4_error;
      if(expression_error) return 0;
      return scr_point(x, y);
    }

    // String argument, handled before the generic numeric-arg path
    if(f == FUNC_LEN || f == FUNC_ASC || f == FUNC_VAL)
      return str_to_num(f);

    if(*txtpos != '(')
      goto expr4_error;

    txtpos++;
    a = expression();
    if(*txtpos != ')')
      goto expr4_error;
    txtpos++;
    switch(f)
    {
    case FUNC_PLAYING:       // 1 while the sound chip's voice a is busy (sound.ino)
      return snd_playing(a);

    case FUNC_PEEK:
      if((unsigned short)a >= mem_size()) fail(ERR_VALUE);
      if(expression_error) return 0;
      return program_start[a];

    case FUNC_ABS:
      if(a < 0)
        return -a;
      return a;

    case FUNC_AREAD:
      // channels 0-7 are pins 24-31; pins 0-7 are the keyboard, SD card and SPI
      if(a >= 0 && a < 8) a += 24;
      pinMode( a, INPUT );
      return analogRead( a );
    case FUNC_DREAD:
      pinMode( a, INPUT );
      return digitalRead( a );

    case FUNC_RND:
      return random( a );

    case FUNC_SQR:
      if(a < 0) { fail(ERR_VALUE); return 0; }
      return (short int)sqrt((float)a);

    case FUNC_SGN:
      if(a < 0) return -1;
      if(a > 0) return 1;
      return 0;

    case FUNC_CHR:
      return a; // returns the code unchanged; PRINT detects CHR and calls outchar

    case FUNC_SIN:
      return sin_deg(a);

    case FUNC_COS:
      return sin_deg(a % 360 + 90);

#ifdef ENABLE_EEPROM
    case FUNC_ESLOT:         // what slot a holds: 0 empty, 1 program, 2 data; -1 no such slot
      {
        if(!refresh_ecard()) { fail(ERR_NOCARD); return 0; }
        uint8_t sc = ee_slot_count();
        if(a < 0 || a >= (short int)sc) return -1;
        uint8_t first = ee_read((long)a * ee_slot_size(sc));
        if(first == 0x00 || first == 0xFF) return 0;
        return first == EE_DATA_MARK ? 2 : 1;
      }
    case FUNC_ELEN:          // bytes of data EWRITE saved in slot a, 0 if it holds none
      {
        if(!refresh_ecard()) { fail(ERR_NOCARD); return 0; }
        uint8_t sc = ee_slot_count();
        if(a < 0 || a >= (short int)sc) { fail(ERR_SLOT); return 0; }
        long base = (long)a * ee_slot_size(sc);
        if(ee_read(base) != EE_DATA_MARK) return 0;
        return (short int)(ee_read(base + 1) + 256 * ee_read(base + 2));
      }
#endif
    }
  }

  if(*txtpos == '(')
  {
    short int a;
    txtpos++;
    a = expression();
    if(*txtpos != ')')
      goto expr4_error;

    txtpos++;
    return a;
  }

expr4_error:
  fail(ERR_SYNTAX);
  return 0;

}

/***************************************************************************/
static short int expr3(void)
{
  short int a,b;

  a = expr4();

  while(1)
  {
    ignore_blanks(); // fix for eg:  100 a = a + 1
    if(*txtpos == '*')
    {
      txtpos++;
      b = expr4();
      a *= b;
    }
    else if(*txtpos == '/')
    {
      txtpos++;
      b = expr4();
      if(b != 0)
        a /= b;
      else
        fail(ERR_DIV0);
    }
    else if(*txtpos == '%')
    {
      txtpos++;
      b = expr4();
      if(b != 0)
        a %= b;
      else
        fail(ERR_DIV0);
    }
    else
      return a;
  }
}

/***************************************************************************/
static short int expr2(void)
{
  short int a,b;

  if(*txtpos == '-' || *txtpos == '+')
    a = 0;
  else
    a = expr3();

  while(1)
  {
    if(*txtpos == '-')
    {
      txtpos++;
      b = expr3();
      a -= b;
    }
    else if(*txtpos == '+')
    {
      txtpos++;
      b = expr3();
      a += b;
    }
    else
      return a;
  }
}
/***************************************************************************/
static short int expr_relop(void)
{
  short int a,b;

  if(at_string()) return str_compare();

  a = expr2();

  if(expression_error) return a;

  ignore_blanks();
  // Most numbers are followed by a comma or the end of the statement: only
  // look in the table if a relational operator could start here
  if(*txtpos != '<' && *txtpos != '>' && *txtpos != '=' && *txtpos != '!')
    return a;
  scantable(relop_tab);
  if(table_index == RELOP_UNKNOWN)
    return a;

  switch(table_index)
  {
  case RELOP_GE:
    b = expr2();
    if(a >= b) return 1;
    break;
  case RELOP_NE:
  case RELOP_NE_BANG:
    b = expr2();
    if(a != b) return 1;
    break;
  case RELOP_GT:
    b = expr2();
    if(a > b) return 1;
    break;
  case RELOP_EQ:
    b = expr2();
    if(a == b) return 1;
    break;
  case RELOP_LE:
    b = expr2();
    if(a <= b) return 1;
    break;
  case RELOP_LT:
    b = expr2();
    if(a < b) return 1;
    break;
  }
  return 0;
}

/***************************************************************************/
static short int expression(void)
{
  if(stack_free() < STACK_RESERVE) {   // nested too deeply
    fail(ERR_NEST);
    return 0;
  }
  short int a = expr_relop();
  if(expression_error) return a;
  while(1) {
    ignore_blanks();
    // AND and OR are tokens in a program, text in an INPUT reply or DATA
    unsigned char ch = *txtpos;
    if(ch != TOK_LOGOP + LOGOP_AND && ch != TOK_LOGOP + LOGOP_OR && ch != 'A' && ch != 'O') return a;
    scantable(logop_tab);
    if(table_index == LOGOP_UNKNOWN) return a;
    unsigned char op = table_index;
    short int b = expr_relop();
    if(expression_error) return a;
    // Bitwise, as in most BASICs. Comparisons yield 0/1, so conditions still work.
    a = (op == LOGOP_AND) ? (a & b) : (a | b);
  }
}
