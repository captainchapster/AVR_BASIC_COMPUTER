// AVR BASIC Computer: firmware for the colour video card (hardware/rev2/cards/colour_video).
// An ATmega1284P at 20 MHz. Board: MightyCore ATmega1284, 20 MHz external crystal, no
// bootloader; flash it through the card's own ISP header J3.
//
// Two kinds of picture, chosen by the card's VGA / TV switch (PC3), which it watches: flicked
// at any time, the picture changes over, keeping what is on it:
//   VGA: 640 x 480 at 60 Hz for a VGA monitor, separate syncs, each picture line drawn twice
//   TV:  15 kHz RGB for a TV's SCART socket, PAL timing (50 Hz), composite sync on HSYNC
// Both come out of the same VGA socket.
//
// The picture: 256 x 192 pixels, 1 bit each (pix, 32 bytes a line, top line first, bit 7 on
// the left), and a colour byte for each 8 x 8 cell (attr, 32 a row): paper * 16 + ink, each
// 0-15 as intensity, red, green, blue (bits 3-0), CGA's palette. The scan lines are drawn by
// video.S, from timer 1's interrupts; everything here runs between them.
//
// The main computer sends commands over the system bus: SPI, the card a slave on BUS_CS1.
// It may send a byte only while BUS_GPIO1 (PD7) is high; the card drops it while it is
// drawing the picture (the CPU has no time then) and when its buffer is nearly full. It
// answers only READ: the chip drives MISO only while BUS_CS1 (its SS) is low, so it can't
// clash with the memory card, which shares the line.
//
// The bytes it takes work like a terminal's: a character from 32 to 127 is drawn at the
// text cursor in the current colours, and moves it on (to the next row at the right edge,
// scrolling at the bottom). Control codes:
//   0x08 BS  cursor back one    0x0A LF  next row, column 0   0x0C FF  clear, cursor home
//   0x0D CR  column 0           0x0E     scroll down a row  0x00 and other codes: ignored
// Commands, then their arguments. Coordinates are 16 bits (low byte first, signed), so a
// line may run off the screen; what is off it isn't drawn.
//   0x10 INK c         0x11 PAPER c       0x12 BORDER c      (colours 0-15)
//   0x13 PEN m         how PIXEL, LINE and CIRCLE draw: 0 clear, 1 set, 2 invert
//   0x14 PIXEL x y     0x15 LINE x0 y0 x1 y1                 0x16 CIRCLE x y r
//   0x17 CURSOR col row                  0x18 FILL col row w h attr (colours only)
//   0x19 SCROLL (up one row of cells)    0x1B TESTCARD
//   0x1A POKE lo hi n, n bytes  (address 0-6143 pixels, 6144-6911 colours)
//   0x1C FLIP col row shape  inverts a cell's pixels, for the cursor: 0 its bottom row,
//        1 all of it, 2 its left column. The same again puts it back.
//   0x1D READ x y        is pixel x,y set? The answer, 0xA1 for set and 0xA0 for not (or
//        off the screen), comes back on MISO during a later byte: the main computer sends
//        0x00 until it sees one. It is loaded at a line start, when no byte can be coming in.
//   0x1E SPRITE x y m, 8 bytes  an 8 x 8 sprite, top row first, bit 7 on the left: its
//        set pixels drawn as PEN m (0 clear, 1 set, 2 invert) would draw them
//   0x1F BLOCK col row w m  w cells along a row: m 0 blanks them in the current colours,
//        1 inverts their pixels (for a bar; the same again puts them back)
// x is 0-255 and y 0-191, 0,0 at the top left; col 0-31 and row 0-23 are the 8 x 8 cells.
// Setting a pixel (or inverting it) gives its cell the current colours, as on a ZX Spectrum.

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include "font.h"

// ---------------------------------------------------------------- timing (20 MHz cycles)
#define LINE_CYCLES 1280        // 64 us
#define HSYNC 94                // 4.7 us of sync at the start of each line
#define LINES 312               // a frame: 50.08 Hz, not interlaced, as 80s home computers did
#define VSYNC_LINES 3           // lines 0-2: long sync pulses
#define FIRST_VISIBLE 24        // the border runs from here...
#define LAST_VISIBLE 300        // ...to here
#define PIC_TOP 66              // the 192 picture lines, in the middle
#define ISR_AT 110              // compare B: the line interrupt, so the picture starts 10.4 us in

// VGA (see video.S)
#define VGA_LINE_CYCLES 640     // 32 us: 31.25 kHz
#define VGA_HSYNC 80            // 4 us of sync at the start of each line
#define VGA_LINES 525           // 59.5 Hz
#define VGA_VISIBLE 35          // lines 35-514 show; the rest is the vertical sync and porches
#define VGA_PIC_TOP 83          // the picture's 384 lines, 48 of border above and below
#define VGA_PIC_LINES 384
#define VGA_BLANK_PHASE 66      // timer 2's count at the start, so that it reaches BOTTOM at cycle 112

#define BLANK_BIT 6             // PD6: 74HC157 /E, high = black (on VGA timer 2's OC2B drives it)
#define VSYNC_BIT 4             // PD4: vertical sync, VGA only
#define MODE_BIT 3              // PC3: the VGA / TV switch, low for TV
#define READY_BIT 7             // PD7: BUS_GPIO1, high = may send
#define IRQ_BIT 2               // PD2: BUS_IRQ, open drain, pulsed at each frame's start
#define LATCH_BIT 2             // PC2: 74HC574 clock

extern "C" {
uint8_t pix[192 * 32];
uint8_t attr[24 * 32];
volatile uint8_t vid_kind;      // this line: 0 nothing, 1 border, 2 picture
volatile uint8_t vid_border;    // the border colour, as ink and paper
volatile uint8_t vid_ready;     // the line handler may raise BUS_GPIO1 at its end
volatile uint16_t vid_pix, vid_attr;   // this picture line's bytes
volatile uint16_t vid_line;     // the line being drawn, 0-311
volatile uint8_t vid_frames;    // counts frames
volatile uint8_t vid_row8;      // the picture line within its row of cells
uint8_t vid_info[VGA_LINES];    // each line's flags, for the line start interrupt (video.S)
volatile uint8_t vid_answer_wait;   // VGA: a READ answer waits a line with BUS_GPIO1 low
// The commands come in here from the SPI interrupt (video.S)
volatile uint8_t spi_ring[256];
volatile uint8_t spi_head, spi_tail;
volatile uint8_t spi_answer;    // for the main computer: SPDR takes it at the next line start (0: none)
void vid_sync_start(void);
void vga_sync_start(void);
}
static bool vga;                // the switch, as it was at the start
// vid_info: bits 0-1 the kind of line, then these flags
#define F_PIC_FIRST 0x04        // the picture's first line
#define F_SYNC_SHORT 0x08       // the next line has a normal sync pulse
#define F_SYNC_LONG 0x10        // the next line is a vertical sync line
#define F_FRAME 0x20            // line 2: the end of the vertical sync
#define F_NOT_READY 0x40        // the main computer may not send

static void make_line_info() {
    for (uint16_t l = 0; l < LINES; l++) {
        uint8_t f = 0;
        if (l >= PIC_TOP && l < PIC_TOP + 192) f = 2; else if (l >= FIRST_VISIBLE && l < LAST_VISIBLE) f = 1;
        if (l == PIC_TOP) f |= F_PIC_FIRST;
        if (l == VSYNC_LINES - 1) f |= F_SYNC_SHORT | F_FRAME;
        if (l == LINES - 1) f |= F_SYNC_LONG;
        if (l >= PIC_TOP - 1 && l < PIC_TOP + 192) f |= F_NOT_READY;
        vid_info[l] = f;
    }
}

// VGA (video.S): the vid_info bits
#define V_VISIBLE 0x01
#define V_VSYNC 0x02
#define V_IRQ 0x04
#define V_FRAME 0x08
#define V_NOT_READY 0x10
#define V_PICTURE 0x20

static void make_vga_info() {
    for (uint16_t l = 0; l < VGA_LINES; l++) {
        uint8_t f = 0;
        if (l >= VGA_VISIBLE && l < VGA_VISIBLE + 480) f |= V_VISIBLE;
        if (l < 2) f |= V_VSYNC | V_IRQ;
        if (l == 0) f |= V_FRAME;
        // no bytes from the main computer from two lines before the picture to its end
        if (l >= VGA_PIC_TOP - 2 && l < VGA_PIC_TOP + VGA_PIC_LINES) f |= V_NOT_READY;
        if (l == VGA_PIC_TOP - 1) f |= V_PICTURE;
        vid_info[l] = f;
    }
}

static void video_start(bool to_vga);
static inline bool switch_vga() { return PINC & _BV(MODE_BIT); }

// The switch, flicked: the other picture, once it has read the same for 3 frames (it may bounce)
static void check_switch() {
    static uint8_t frame, frames_other;
    if (frame == vid_frames) return;
    frame = vid_frames;
    if (switch_vga() == vga) frames_other = 0;
    else if (++frames_other >= 3) { frames_other = 0; video_start(!vga); }
}

static uint8_t get() {
    while (spi_head == spi_tail) check_switch();
    uint8_t v = spi_ring[spi_tail];
    spi_tail++;
    return v;
}

static int16_t get16() { uint8_t lo = get(); return (int16_t)(lo | get() << 8); }

// ---------------------------------------------------------------- drawing
static uint8_t colours = 0x07;  // paper * 16 + ink: light grey on black
static uint8_t pen = 1;         // 0 clear, 1 set, 2 invert
static uint8_t cur_col, cur_row;   // the text cursor

static void cls(uint8_t a) {
    for (uint16_t i = 0; i < sizeof pix; i++) pix[i] = 0;
    for (uint16_t i = 0; i < sizeof attr; i++) attr[i] = a;
}

static void plot(int x, int y) {
    if (x < 0 || x > 255 || y < 0 || y > 191) return;
    uint8_t *p = &pix[y * 32 + (x >> 3)], m = 0x80 >> (x & 7);
    if (pen == 0) { *p &= ~m; return; }         // clearing leaves the cell's colours
    if (pen == 2) *p ^= m; else *p |= m;
    attr[(y >> 3) * 32 + (x >> 3)] = colours;
}

static void line_to(int x0, int y0, int x1, int y1) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        plot(x0, y0);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void circle(int cx, int cy, int r) {
    if (r < 0) return;
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        plot(cx + x, cy + y); plot(cx - x, cy + y); plot(cx + x, cy - y); plot(cx - x, cy - y);
        if (x != y) { plot(cx + y, cy + x); plot(cx - y, cy + x); plot(cx + y, cy - x); plot(cx - y, cy - x); }
        y++;
        if (err < 0) err += 2 * y + 1; else { x--; err += 2 * (y - x) + 1; }
    }
}

static void put_char(uint8_t col, uint8_t row, char c) {
    if (col > 31 || row > 23) return;
    if (c < 32 || c > 127) c = '?';
    const uint8_t *g = &font8[(c - 32) * 8];
    uint8_t *p = &pix[row * 8 * 32 + col];
    for (uint8_t i = 0; i < 8; i++, p += 32) *p = pgm_read_byte(g + i);
    attr[row * 32 + col] = colours;
}

static void print_at(uint8_t col, uint8_t row, const char *s) {   // s in flash
    for (char c; (c = pgm_read_byte(s)); s++) put_char(col++, row, c);
}

static void fill(uint8_t col, uint8_t row, uint8_t w, uint8_t h, uint8_t a) {
    for (uint8_t r = row; r < row + h && r < 24; r++)
        for (uint8_t c = col; c < col + w && c < 32; c++) attr[r * 32 + c] = a;
}

static void scroll() {
    for (uint16_t i = 0; i < sizeof pix - 256; i++) pix[i] = pix[i + 256];
    for (uint16_t i = sizeof pix - 256; i < sizeof pix; i++) pix[i] = 0;
    for (uint16_t i = 0; i < sizeof attr - 32; i++) attr[i] = attr[i + 32];
    for (uint16_t i = sizeof attr - 32; i < sizeof attr; i++) attr[i] = colours;
}

static void scroll_down() {
    for (uint16_t i = sizeof pix - 1; i >= 256; i--) pix[i] = pix[i - 256];
    for (uint16_t i = 0; i < 256; i++) pix[i] = 0;
    for (uint16_t i = sizeof attr - 1; i >= 32; i--) attr[i] = attr[i - 32];
    for (uint16_t i = 0; i < 32; i++) attr[i] = colours;
}

static void block(uint8_t col, uint8_t row, uint8_t w, uint8_t m) {
    if (row > 23) return;
    for (; w && col < 32; w--, col++) {
        uint8_t *p = &pix[row * 8 * 32 + col];
        for (uint8_t i = 0; i < 8; i++, p += 32) *p = m ? *p ^ 0xFF : 0;
        if (!m) attr[row * 32 + col] = colours;
    }
}

static void new_row() {
    cur_col = 0;
    if (cur_row < 23) cur_row++; else scroll();
}

static void text_char(char c) {   // a character at the cursor
    if (cur_col > 31) new_row();
    put_char(cur_col++, cur_row, c);
}

static void border(uint8_t c) { vid_border = (c & 15) * 0x11; }

// What the card shows when it starts: its name, the 16 colours, two colours to a cell
static void test_card() {
    border(1);
    cls(0x07);
    colours = 0x1E; fill(0, 0, 32, 1, colours);
    print_at(1, 0, PSTR("AVR BASIC COMPUTER COLOUR CARD"));
    for (uint8_t c = 0; c < 16; c++) {          // the palette: paper bars, the number in ink
        uint8_t ink = (c == 7 || c >= 10) ? 0 : 15;
        fill(c * 2, 2, 2, 3, c * 16 + ink);
        colours = c * 16 + ink;
        char n[3] = {char(c >= 10 ? '1' : ' '), char('0' + c % 10), 0};
        put_char(c * 2, 3, n[0]); put_char(c * 2 + 1, 3, n[1]);
    }
    colours = 0x0F; print_at(1, 6, PSTR("256 X 192 PIXELS, 16 COLOURS"));
    colours = 0x0E; print_at(1, 7, PSTR("INK AND PAPER IN EVERY CELL"));
    colours = 0x0D; print_at(1, 8, vga ? PSTR("VGA 640 X 480, 60 HZ") : PSTR("TV, 15 KHZ RGB, 50 HZ"));
    // a rainbow of lines, each cell taking the colour of the line drawn through it last
    for (uint8_t i = 0; i < 24; i++) {
        colours = 9 + (i % 7);
        line_to(8, 184, 8 + i * 10, 80);
    }
    colours = 0x0B; circle(200, 136, 40);
    colours = 0x0C; circle(200, 136, 28);
    colours = 0x0A; circle(200, 136, 16);
    for (uint8_t y = 0; y < 16; y++)            // fine detail: a checkerboard, white on red
        for (uint8_t x = 0; x < 16; x++) if ((x ^ y) & 1) { colours = 0x4F; plot(240 + x, 72 + y); }
    colours = 0x07;
    print_at(1, 23, PSTR("READY FOR COMMANDS"));
    pen = 1; cur_col = 0; cur_row = 0;
}

// Start the picture, VGA or TV, from scratch: at power-on, and when the switch is flicked
static void video_start(bool to_vga) {
    cli();
    vga = to_vga;
    // everything stopped: no sync, black, busy, BUS_IRQ let go
    GTCCR = 0;
    TCCR0B = 0; TCCR1B = 0; TCCR2B = 0;
    TIMSK0 = 0; TIMSK1 = 0; TIMSK2 = 0;
    TCCR2A = 0;                                  // PD6 (high) blanks again
    UCSR0B = 0; UCSR0C = 0;                      // TXD0 is PD1 again, high
    PORTD |= _BV(BLANK_BIT) | _BV(VSYNC_BIT);
    PORTD &= ~_BV(READY_BIT);
    DDRD &= ~_BV(IRQ_BIT);
    vid_kind = 0; vid_ready = 0; vid_answer_wait = 0;
    // timer 1: fast PWM, TOP = ICR1, OC1A inverting: low (sync) from the line's start to OCR1A
    TCCR1A = _BV(COM1A1) | _BV(COM1A0) | _BV(WGM11);
    TCNT1 = 0;
    TCNT0 = 0;
    if (vga) {
        // USART0 goes into master SPI mode in vga_sync_start, with the timers
        ICR1 = VGA_LINE_CYCLES - 1;
        OCR1A = VGA_HSYNC - 1;
        TIFR1 = 0xFF;
        TIMSK1 = _BV(ICIE1);                     // the line interrupt, at each line's end
        // timer 2: fast PWM, TOP = OCR2A, 80 counts of 8 cycles a line; OC2B (BLANK) goes low
        // at BOTTOM (cycle 112) and high at OCR2B (cycle 624). The line interrupt connects it
        // on the visible lines.
        TCCR2A = _BV(WGM21) | _BV(WGM20);
        OCR2A = VGA_LINE_CYCLES / 8 - 1;
        OCR2B = 64;
        TCNT2 = VGA_BLANK_PHASE;
        TIFR2 = 0xFF;
        // timer 0: CTC, a line long (80 x 8 cycles); compare B drops BUS_GPIO1 112 cycles before
        // the line ends, so that no byte comes in while the line interrupt runs (video.S)
        TCCR0A = _BV(WGM01);
        OCR0A = VGA_LINE_CYCLES / 8 - 1;
        OCR0B = (VGA_LINE_CYCLES - 112) / 8;
        TIFR0 = 0xFF;
        TIMSK0 = _BV(OCIE0B);
        vid_line = VGA_LINES - 1;
        make_vga_info();
        vga_sync_start();
    } else {
        // USART0 goes into master SPI mode (MSB first) in vid_sync_start, with timer 1
        ICR1 = LINE_CYCLES - 1;
        OCR1A = HSYNC - 1;
        OCR1B = ISR_AT;
        TIFR1 = 0xFF;
        TIMSK1 = _BV(TOIE1) | _BV(OCIE1B);
        // timer 0: CTC, a line long (160 x 8 cycles); compare B drops BUS_GPIO1 near the line's end
        TCCR0A = _BV(WGM01);
        OCR0A = LINE_CYCLES / 8 - 1;
        OCR0B = (LINE_CYCLES - 168) / 8;    // 139: see TIMER0_COMPB_vect in video.S
        TIFR0 = 0xFF;
        TIMSK0 = _BV(OCIE0B);
        vid_line = 0;
        make_line_info();
        vid_sync_start();
    }
    sei();
}

void setup() {
    cli();
    TIMSK0 = 0;                                  // no millis(): timer 0 is needed below
    // ports: PA0-PA7 colours out, PC2 latch, PC3 the switch (pulled up), PD6 blank (high),
    // PD7 ready (low), PD5 sync, PD4 vertical sync (high), PD1 pixels (TXD0), PB0 XCK0;
    // PD2 IRQ is open drain: low when output
    DDRA = 0xFF; PORTA = 0;
    DDRC = _BV(LATCH_BIT); PORTC = _BV(MODE_BIT);
    PORTD = _BV(BLANK_BIT) | _BV(VSYNC_BIT) | _BV(5) | _BV(1);
    DDRD = _BV(BLANK_BIT) | _BV(READY_BIT) | _BV(VSYNC_BIT) | _BV(5) | _BV(1);
    DDRB = _BV(0) | _BV(6);                      // MISO: the SPI drives it only while SS is low
    // SPI slave, mode 0, interrupt per byte
    SPCR = _BV(SPE) | _BV(SPIE);
    __builtin_avr_delay_cycles(200);             // the pull-up charges the switch's wire
    vga = switch_vga();
    test_card();
    video_start(vga);
}

void loop() {
    uint8_t c = get();
    if (c >= 32) { if (c < 128) text_char(c); return; }
    switch (c) {
    case 0x08: if (cur_col) cur_col--; break;
    case 0x0A: new_row(); break;
    case 0x0C: cls(colours); cur_col = cur_row = 0; break;
    case 0x0D: cur_col = 0; break;
    case 0x0E: scroll_down(); break;
    case 0x10: colours = (colours & 0xF0) | (get() & 15); break;
    case 0x11: colours = (colours & 0x0F) | (get() & 15) << 4; break;
    case 0x12: border(get()); break;
    case 0x13: pen = get(); break;
    case 0x14: { int x = get16(); plot(x, get16()); break; }
    case 0x15: { int x0 = get16(), y0 = get16(), x1 = get16(); line_to(x0, y0, x1, get16()); break; }
    case 0x16: { int x = get16(), y = get16(); circle(x, y, get16()); break; }
    case 0x17: { uint8_t col = get(), row = get(); cur_col = col > 31 ? 31 : col; cur_row = row > 23 ? 23 : row; break; }
    case 0x18: { uint8_t col = get(), row = get(), w = get(), h = get(); fill(col, row, w, h, get()); break; }
    case 0x19: scroll(); break;
    case 0x1A: {
        uint16_t a = get(); a |= get() << 8; uint8_t n = get();
        while (n--) { uint8_t v = get(); if (a < sizeof pix) pix[a] = v; else if (a < sizeof pix + sizeof attr) attr[a - sizeof pix] = v; a++; }
        break;
    }
    case 0x1B: test_card(); break;
    case 0x1D: {
        int x = get16(), y = get16();
        bool set = x >= 0 && x <= 255 && y >= 0 && y <= 191 && (pix[y * 32 + (x >> 3)] & (0x80 >> (x & 7)));
        spi_answer = set ? 0xA1 : 0xA0;
        break;
    }
    case 0x1E: {
        int x = get16(), y = get16();
        uint8_t m = get(), was = pen;
        pen = m;
        for (uint8_t i = 0; i < 8; i++) {
            uint8_t b = get();
            for (uint8_t j = 0; j < 8; j++, b <<= 1) if (b & 0x80) plot(x + j, y + i);
        }
        pen = was;
        break;
    }
    case 0x1C: {
        uint8_t col = get(), row = get(), shape = get();
        if (col > 31 || row > 23) break;
        uint8_t *p = &pix[row * 8 * 32 + col];
        for (uint8_t i = 0; i < 8; i++, p += 32)
            *p ^= shape == 1 ? 0xFF : shape == 2 ? 0x80 : i == 7 ? 0xFF : 0;
        break;
    }
    case 0x1F: { uint8_t col = get(), row = get(), w = get(); block(col, row, w, get()); break; }
    default: break;   // 0x00 NOP, and anything unknown
    }
}
