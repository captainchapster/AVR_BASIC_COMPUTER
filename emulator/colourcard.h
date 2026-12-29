// The colour video card (hardware/rev2/cards/colour_video): its ATmega1284P at 20 MHz and
// the parts around it, cycle by cycle. The 74HC574 colour latch takes port A on PC2's rising
// edge; the 74HC157 passes the ink colour (the latch's low half) while TXD0 is high and the
// paper colour (high half) while it is low, or black while BLANK (PD6, or timer 2's OC2B on
// it) is high. The sync is timer 1's OC1A, and on VGA the vertical sync PD4. Each cycle's
// colour is kept, so the picture is what the card's pins put out.
//
// The card's VGA / TV switch (PC3, read as it starts): VGA is 640 x 480 at 60 Hz, 640 cycles
// a line and 525 lines; TV is 15 kHz RGB, PAL's 1280 cycles a line and 312 lines.
//
// Used by the main emulator (machine.h, the card on the system bus) and by cardemu.cpp
// (the card alone, with timing checks).
#pragma once
#include "avr.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

struct ColourCard : Board {
    static constexpr uint32_t F_CPU = 20000000;
    static constexpr int LINE = 1280, LINES = 312;      // TV
    // The part of the frame a 4:3 TV shows: 52 us of each line (cycles 200-1240), lines 24-311
    static constexpr int TV_COL0 = 200, TV_COLS = 1040, TV_ROW0 = 24, TV_ROWS = 288;
    // VGA: what a monitor shows of 640 x 480, cycles 112-624 of lines 35-514
    static constexpr int VGA_LINE = 640, VGA_LINES = 525;
    static constexpr int VGA_COL0 = 112, VGA_COLS = 512, VGA_ROW0 = 35, VGA_ROWS = 480;
    static constexpr int MAX_CYCLES = 1280 * 525;

    bool vga = true;              // the switch (the card watches it)
    bool vga_now = true;          // the picture the card is making: from its timer 1
    int line_len() const { return vga_now ? VGA_LINE : LINE; }
    int lines() const { return vga_now ? VGA_LINES : LINES; }
    int col0() const { return vga_now ? VGA_COL0 : TV_COL0; }
    int row0() const { return vga_now ? VGA_ROW0 : TV_ROW0; }
    int shown_w() const { return (vga_now ? VGA_COLS : TV_COLS) / 2; }   // 2 cycles to a pixel
    int shown_h() const { return vga_now ? VGA_ROWS : TV_ROWS; }

    Avr cpu;
    bool loaded = false;
    uint8_t latch = 0;
    bool blank = true, clk = false;
    bool ss_low = false;          // BUS_CS1 from the main computer (the card's PB4, SS)
    // this frame: the colour of every cycle (0x80 added while blanked) and the sync level
    std::vector<uint8_t> img = std::vector<uint8_t>(MAX_CYCLES, 0x80);
    std::vector<uint8_t> sync = std::vector<uint8_t>(MAX_CYCLES, 1);
    // the last whole frame, as a TV or monitor shows it, 2 cycles to a pixel (shown_w() x
    // shown_h(); a pixel of the picture is 4 cycles on the TV, 2 on VGA)
    std::vector<uint8_t> shown = std::vector<uint8_t>(TV_COLS / 2 * VGA_ROWS, 0x80);
    uint32_t shown_frames = 0;    // counts the frames copied to shown
    int row = -1;                 // line of the frame (-1: waiting for the first vertical sync)
    int prev_col = 0;
    bool line_vsync = false, prev_vsync = false;
    long frames = 0;

    ColourCard() { cpu.board = this; }

    // Loads the card's firmware. Returns an error, or "".
    std::string load_elf(const char *path) {
        FILE *f = fopen(path, "rb");
        if (!f) return std::string("can't open ") + path;
        std::vector<uint8_t> b; uint8_t buf[65536]; size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
        fclose(f);
        auto u16 = [&](size_t o) { return (uint32_t)(b[o] | b[o + 1] << 8); };
        auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
        if (b.size() < 52 || memcmp(b.data(), "\x7f" "ELF", 4) || u16(18) != 0x53) return std::string(path) + " is not an AVR ELF file";
        uint32_t phoff = u32(28), shoff = u32(32); int phnum = u16(44), shnum = u16(48), shent = u16(46);
        for (int i = 0; i < phnum; i++) {
            size_t p = phoff + i * 32;
            uint32_t type = u32(p), off = u32(p + 4), paddr = u32(p + 12), filesz = u32(p + 16);
            if (type != 1 || paddr >= 0x800000 || !filesz) continue;
            for (uint32_t k = 0; k < filesz && paddr + k < 0x20000; k++) {
                uint32_t a = paddr + k; uint16_t &w = cpu.flash[a >> 1];
                w = (a & 1) ? (w & 0x00FF) | b[off + k] << 8 : (w & 0xFF00) | b[off + k];
            }
        }
        pix_addr = font_addr = 0;   // for reading the screen as text
        for (int i = 0; i < shnum; i++) {
            size_t s = shoff + i * shent;
            if (u32(s + 4) != 2) continue;   // SHT_SYMTAB
            uint32_t off = u32(s + 16), size = u32(s + 20), link = u32(s + 24);
            uint32_t stroff = u32(shoff + link * shent + 16);
            for (uint32_t e = off; e + 16 <= off + size; e += 16) {
                std::string name = (const char *)&b[stroff + u32(e)];
                if (name == "pix") pix_addr = u32(e + 4) & 0xFFFF;
                else if (name.find("font8") != std::string::npos && u32(e + 4) < 0x800000) font_addr = u32(e + 4);
            }
        }
        loaded = true;
        reset();
        return "";
    }
    uint32_t pix_addr = 0, font_addr = 0;
    // The card's 32 x 24 cells as text, matched against its font (a cell that matches no
    // character, such as one with the cursor on it, is '?')
    std::string screen_text() {
        if (!pix_addr || !font_addr) return "<no colour screen>\n";
        std::string out;
        for (int row = 0; row < 24; row++) {
            std::string line;
            for (int col = 0; col < 32; col++) {
                char best = '?';
                for (int ch = 32; ch < 128 && best == '?'; ch++) {
                    bool ok = true;
                    for (int i = 0; i < 8 && ok; i++)
                        ok = cpu.d[pix_addr + row * 256 + i * 32 + col] == cpu.flash_byte(font_addr + (ch - 32) * 8 + i);
                    if (ok) best = (char)ch;
                }
                line += best;
            }
            while (!line.empty() && line.back() == ' ') line.pop_back();
            out += line + "\n";
        }
        while (out.size() > 1 && out[out.size() - 1] == '\n' && out[out.size() - 2] == '\n') out.pop_back();
        return out;
    }

    void reset() {
        cpu.reset();
        latch = 0; blank = true; clk = false; row = -1; prev_col = 0; vga_now = vga;
        std::fill(shown.begin(), shown.end(), 0x80);
        line_vsync = prev_vsync = false;
    }

    // The bus lines the card drives
    bool ready() { return cpu.d[Avr::PORTD] & cpu.d[Avr::DDRD] & 0x80; }   // BUS_GPIO1 (PD7)
    bool irq_low() { return cpu.d[Avr::DDRD] & 0x04 && !(cpu.d[Avr::PORTD] & 0x04); }   // BUS_IRQ (PD2), open drain

    // The colours of the DAC: each colour bit through 680 ohms and the intensity bit through
    // 1.3k into each channel, into the TV's 75 ohms: CGA's levels
    static void rgb(uint8_t c, uint8_t &r, uint8_t &g, uint8_t &b) {
        auto level = [](bool on, bool i) {
            double gsum = 1 / 680.0 + 1 / 1300.0 + 1 / 75.0;
            return (on * 5.0 / 680.0 + i * 5.0 / 1300.0) / gsum;
        };
        auto v = [&](int bit) { double x = level(c >> bit & 1, c >> 3 & 1) / 0.7 * 255; return (uint8_t)(x > 255 ? 255 : x + 0.5); };
        r = v(2); g = v(1); b = v(0);
    }

    // ---- hooks for cardemu's measurements
    virtual void on_latch(Avr &) {}
    virtual void on_blank(Avr &, bool, int) {}   // col: timer 1's count as it changed
    virtual void on_tick(Avr &, int) {}
    virtual void on_frame() {}

    // ---- Board
    uint8_t ext_pins(int port, uint8_t &driven) override {
        if (port == 1) { driven = 0x10; return ss_low ? 0 : 0x10; }   // PB4: SS
        if (port == 3) { driven = 0x04; return 0x04; }                // PD2: BUS_IRQ's pull-up
        if (port == 2) { driven = vga ? 0 : 0x08; return 0; }        // PC3: the switch, to ground for TV
        driven = 0; return 0;
    }
    void pins_changed(Avr &a, int port) override {
        if (port == 2) {
            bool now = a.d[Avr::PORTC] & 4;
            if (now && !clk) { latch = a.d[Avr::PORTA] & a.d[Avr::DDRA]; on_latch(a); }
            clk = now;
        } else if (port == 3 && !a.oc2b_on()) {
            bool b = a.d[Avr::PORTD] & 0x40;
            if (b != blank) on_blank(a, b, col_now(a, 0));
            blank = b;
        }
    }
    uint8_t spi(Avr &, uint8_t) override { return 0xFF; }   // the card is never a master
    int col_now(Avr &a, int back) {   // timer 1's count, back cycles ago
        int c = (int)a.t1cnt - back;
        while (c < 0) c += line_len();
        return c;
    }
    void tick(Avr &a, int n) override {
        // VGA or TV: from timer 1's line length, so that the picture follows the card's switch
        bool v = (a.d[Avr::ICR1L] | a.d[Avr::ICR1H] << 8) == VGA_LINE - 1;
        if (v != vga_now && (a.d[Avr::TCCR1B] & 7)) {
            vga_now = v; row = -1; prev_col = 0; line_vsync = prev_vsync = false;
            std::fill(shown.begin(), shown.end(), 0x80);
        }
        bool sp = a.mspim(), pwm_blank = a.oc2b_on() && (a.d[Avr::DDRD] & 0x40);
        const int L = line_len(), N = lines();
        bool vs = vga_now && (a.d[Avr::DDRD] & 0x10) && !(a.d[Avr::PORTD] & 0x10);
        for (int i = 0; i < n; i++) {
            int col = col_now(a, n - 1 - i);
            if (col < prev_col) new_line();
            prev_col = col;
            if (vga_now ? vs : (col > 300 && col < 1000 && !a.oc1a)) line_vsync = true;
            if (pwm_blank) {
                bool b = a.oc2b_trace[i < 16 ? i : 15];
                if (b != blank) { blank = b; on_blank(a, b, col); }
            }
            if (row < 0 || row >= N) continue;
            bool txd = sp ? a.txd_trace[i < 16 ? i : 15] : true;
            uint8_t c = blank ? 0x80 : (txd ? latch & 15 : latch >> 4);
            img[row * L + col] = c;
            sync[row * L + col] = a.oc1a && !(vga_now && vs);
        }
        on_tick(a, n);
    }
    void new_line() {
        if (line_vsync && !prev_vsync) {   // the line that ended was the frame's first (line 0)
            if (row >= 0) { frames++; copy_shown(); }
            row = 1;                       // so row is the firmware's line number
            on_frame();
        } else if (row >= 0) row++;
        prev_vsync = line_vsync;
        line_vsync = false;
    }
    void copy_shown() {
        const int w = shown_w(), L = line_len();
        for (int y = 0; y < shown_h(); y++) {
            const uint8_t *src = &img[(row0() + y) * L + col0()];
            uint8_t *dst = &shown[y * w];
            for (int x = 0; x < w; x++) dst[x] = src[x * 2];
        }
        shown_frames++;
    }
};
