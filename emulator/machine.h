// The BASIC computer around the chip: firmware loading, the PS/2 keyboard,
// the 25LC640 memory card on the STORAGE socket, the speaker, the screen,
// the colour video card and the sound chip on the system bus, the Rev 2 board's DS1307
// clock, and a typist that types text in for paste and for scripted runs.
#pragma once
#include "avr.h"
#include "colourcard.h"
#include "soundcard.h"
#include "ds1307.h"
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>
#include <map>
#include <functional>

struct Machine : Board {
    Avr cpu;
    std::map<std::string, std::pair<uint32_t, uint32_t>> syms;   // name -> (address, size)
    uint16_t display_addr = 0;          // TVout's display struct in RAM
    uint32_t getln_lo = 0, getln_hi = 0;
    uint32_t font_addr = 0;             // font6x8 in flash, for reading the screen as text

    Machine() { cpu.board = this; memset(card, 0xFF, sizeof card); }

    // ------------------------------------------------------------ firmware
    std::string load_elf(const char *path) {
        FILE *f = fopen(path, "rb");
        if (!f) return std::string("can't open ") + path;
        std::vector<uint8_t> b;
        uint8_t buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
        fclose(f);
        auto u16 = [&](size_t o) { return (uint32_t)(b[o] | b[o + 1] << 8); };
        auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
        if (b.size() < 52 || memcmp(b.data(), "\x7f" "ELF", 4) || b[4] != 1 || u16(18) != 0x53)
            return std::string(path) + " is not an AVR ELF file";
        uint32_t phoff = u32(28), shoff = u32(32);
        int phnum = u16(44), shnum = u16(48), shent = u16(46);
        for (int i = 0; i < phnum; i++) {
            size_t p = phoff + i * 32;
            uint32_t type = u32(p), off = u32(p + 4), paddr = u32(p + 12), filesz = u32(p + 16);
            if (type != 1 || paddr >= 0x800000 || !filesz) continue;
            for (uint32_t k = 0; k < filesz && paddr + k < 0x20000; k++) {
                uint32_t a = paddr + k;
                uint16_t &w = cpu.flash[a >> 1];
                w = (a & 1) ? (w & 0x00FF) | b[off + k] << 8 : (w & 0xFF00) | b[off + k];
            }
        }
        for (int i = 0; i < shnum; i++) {
            size_t s = shoff + i * shent;
            if (u32(s + 4) != 2) continue;   // SHT_SYMTAB
            uint32_t off = u32(s + 16), size = u32(s + 20), link = u32(s + 24);
            uint32_t stroff = u32(shoff + link * shent + 16);
            for (uint32_t e = off; e + 16 <= off + size; e += 16) {
                const char *name = (const char *)&b[stroff + u32(e)];
                if (*name) syms[name] = {u32(e + 4), u32(e + 8)};
            }
        }
        if (!syms.count("display")) return "the firmware has no TVout 'display' symbol";
        display_addr = syms["display"].first & 0xFFFF;
        for (auto &s : syms)
            if ((s.first.rfind("_ZL5getln", 0) == 0 || s.first == "getln") && s.second.first < 0x800000) { getln_lo = s.second.first; getln_hi = s.second.first + s.second.second; }
        if (getln_hi) cpu.track_pc = getln_lo / 2;
        if (syms.count("font6x8")) font_addr = syms["font6x8"].first;
        // The keyboard library's get_ascii_code() runs each time the firmware looks for a key.
        for (auto &s : syms)   // the compiler may have renamed it, e.g. "..._codev.constprop.4"
            if (s.first.rfind("_ZL14get_ascii_codev", 0) == 0 && s.second.first < 0x800000) cpu.poll_pc = s.second.first / 2;
        reset();
        return "";
    }

    // ------------------------------------------------------------ colour video card
    // A second chip at 20 MHz, run in step with this one (5 of its cycles to 4 of ours),
    // on the system bus: SPI with BUS_CS1 on PB1, BUS_GPIO1 (its PD7) on our PD6, BUS_IRQ
    // (its PD2, open drain, R12 pulls it up) on our PB2. The card has its own reset, so
    // F11 doesn't restart it; taking it out and putting it back in does.
    ColourCard colour;
    bool colour_in = false;
    uint64_t col_base_main = 0, col_base_card = 0;
    std::deque<std::pair<uint64_t, uint8_t>> col_spi;   // bytes on their way: (card cycle, byte)
    bool col_unread = false;      // a byte is in the card's SPDR, not read yet
    uint32_t col_lost = 0;        // bytes that came before the card read the one before
    std::vector<std::pair<int, uint32_t>> col_lost_log;   // (card's timer 1 count, pc) of the first
    bool bus_cs1_low() { return (cpu.d[Avr::DDRB] & 0x02) && !(cpu.d[Avr::PORTB] & 0x02); }
    void set_colour(bool in) {
        if (in == colour_in || (in && !colour.loaded)) return;
        colour_in = in;
        if (in) { colour.reset(); col_base_main = cpu.cyc; col_base_card = colour.cpu.cyc; col_spi.clear(); }
    }
    void colour_run() {
        uint64_t target = col_base_card + (cpu.cyc - col_base_main) * 5 / 4;
        while (colour.cpu.cyc < target) {
            if (!col_spi.empty() && colour.cpu.cyc >= col_spi.front().first) {
                if (col_unread) {   // the last byte is still in SPDR: this one replaces it
                    col_lost++;
                    if (col_lost_log.size() < 8) col_lost_log.push_back({colour.cpu.t1cnt, colour.cpu.pc * 2});
                }
                colour.cpu.spi_slave_byte(col_spi.front().second);
                col_spi.pop_front();
                col_unread = true;
            }
            colour.cpu.last_io_read = 0;
            colour.cpu.step();
            if (col_unread && colour.cpu.last_io_read == Avr::SPDR) col_unread = false;
        }
    }

    // ------------------------------------------------------------ sound chip
    // A third chip, an ATmega328P on our clock, run in step like the colour card: SPI with
    // BUS_CS2 on PB3, its ready (BUS_GPIO2, its PD7) on our PC3, its reset on our PD4. Its
    // sound goes to the amplifier, mixed with the speaker pin's.
    SoundCard sound;
    bool sound_in = false;
    uint64_t snd_base_main = 0, snd_base_card = 0;
    std::deque<std::pair<uint64_t, uint8_t>> snd_spi;
    bool snd_unread = false;
    uint32_t snd_lost = 0;
    bool bus_cs2_low() { return (cpu.d[Avr::DDRB] & 0x08) && !(cpu.d[Avr::PORTB] & 0x08); }
    void set_sound(bool in) {
        if (in == sound_in || (in && !sound.loaded)) return;
        sound_in = in;
        if (in) { sound.reset(); snd_base_main = cpu.cyc; snd_base_card = sound.cpu.cyc; snd_spi.clear(); snd_unread = false; }
    }
    void snd_sync() { snd_base_main = cpu.cyc; snd_base_card = sound.cpu.cyc; }
    void sound_run() {
        if (sound.in_reset) { snd_sync(); return; }   // held in reset: it doesn't run
        uint64_t target = snd_base_card + (cpu.cyc - snd_base_main) * (sound.clock_hz() / 1000) / (Avr::F_CPU / 1000);
        while (sound.cpu.cyc < target) {
            if (!snd_spi.empty() && sound.cpu.cyc >= snd_spi.front().first) {
                if (snd_unread) snd_lost++;
                sound.cpu.spi_slave_byte(snd_spi.front().second);
                snd_spi.pop_front();
                snd_unread = true;
            }
            sound.cpu.last_io_read = 0;
            sound.cpu.step();
            if (snd_unread && sound.cpu.last_io_read == Avr::SPDR) snd_unread = false;
        }
    }

    bool hold_key = false;   // --hold-key: the space bar is held down through power-on
    void reset() {
        cpu.reset();
        kbq.clear(); typist.clear(); waiting = false;
        if (hold_key) { for (int i = 0; i < 6; i++) key(0x29, false, true); key(0x29, false, false); }   // with its repeats
        rts = inhibited = false; cs_low = false; card_state = CARD_IDLE;
    }

    // ------------------------------------------------------------ screen
    // The framebuffer: hres bytes per row (8 pixels per byte, MSB on the left).
    bool screen(const uint8_t *&fb, int &bytes_per_row, int &rows) {
        const uint8_t *dsp = &cpu.d[display_addr];
        bytes_per_row = dsp[10]; rows = dsp[9];
        uint16_t p = dsp[15] | dsp[16] << 8;
        if (!bytes_per_row || !rows || p < 0x100 || p + bytes_per_row * rows > 0x4100) return false;
        fb = &cpu.d[p];
        return true;
    }
    bool pixel(int x, int y) {
        const uint8_t *fb; int w, h;
        if (!screen(fb, w, h) || x >= w * 8 || y >= h) return false;
        return fb[y * w + x / 8] & (0x80 >> (x & 7));
    }
    // The screen as text, read by matching 6x8 cells against the font.
    std::string screen_text() {
        const uint8_t *fb; int w, h;
        if (!screen(fb, w, h) || !font_addr) return "<no screen>\n";
        int fw = cpu.flash_byte(font_addr), fh = cpu.flash_byte(font_addr + 1), first = cpu.flash_byte(font_addr + 2);
        std::string out;
        for (int y = 0; y + fh <= h; y += fh) {
            std::string line;
            for (int x = 0; x + fw <= w * 8; x += fw) {
                char best = '?';
                for (int ch = first; ch < 128; ch++) {
                    bool ok = true;
                    for (int r = 0; r < fh && ok; r++) {
                        uint8_t g = cpu.flash_byte(font_addr + 3 + (ch - first) * fh + r);
                        for (int c = 0; c < fw && ok; c++)
                            ok = bool(g & (0x80 >> c)) == pixel(x + c, y + r);
                    }
                    if (ok) { best = (char)ch; break; }
                }
                line += best;
            }
            while (!line.empty() && line.back() == ' ') line.pop_back();
            out += line + "\n";
        }
        while (out.size() > 1 && out[out.size() - 1] == '\n' && out[out.size() - 2] == '\n') out.pop_back();
        return out;
    }

    // ------------------------------------------------------------ keyboard
    // Scan codes (set 2) waiting to be sent, one byte per millisecond as a real keyboard would.
    std::deque<uint8_t> kbq;
    uint64_t kb_next = 0;

    void key(uint8_t code, bool ext, bool down) {
        if (ext) kbq.push_back(0xE0);
        if (!down) kbq.push_back(0xF0);
        kbq.push_back(code);
    }
    void tap(uint8_t code, bool ext = false, bool shift = false) {
        if (shift) key(0x12, false, true);
        key(code, ext, true); key(code, ext, false);
        if (shift) key(0x12, false, false);
    }
    // US layout: the character a key makes, unshifted and shifted.
    static bool char_key(char ch, uint8_t &code, bool &shift) {
        static const char *keys = "abcdefghijklmnopqrstuvwxyz1234567890`-=[]\\;',./ \t";
        static const char *shifted = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()~_+{}|:\"<>? \t";
        static const uint8_t codes[] = {
            0x1C, 0x32, 0x21, 0x23, 0x24, 0x2B, 0x34, 0x33, 0x43, 0x3B, 0x42, 0x4B, 0x3A, 0x31, 0x44, 0x4D,
            0x15, 0x2D, 0x1B, 0x2C, 0x3C, 0x2A, 0x1D, 0x22, 0x35, 0x1A,
            0x16, 0x1E, 0x26, 0x25, 0x2E, 0x36, 0x3D, 0x3E, 0x46, 0x45,
            0x0E, 0x4E, 0x55, 0x54, 0x5B, 0x5D, 0x4C, 0x52, 0x41, 0x49, 0x4A, 0x29, 0x0D};
        if (!ch) return false;
        if (const char *p = strchr(keys, ch)) { code = codes[p - keys]; shift = false; return true; }
        if (const char *p = strchr(shifted, ch)) { code = codes[p - shifted]; shift = true; return true; }
        return false;
    }

    // Host-to-keyboard commands (ps2_host_send): the keyboard clocks the byte in
    // and acknowledges it, as a real one does.
    bool inhibited = false, rts = false;
    uint64_t rts_t0 = 0;
    static constexpr int PS2_HALF = 640;   // 40 µs: half a PS/2 clock period
    bool host_clk_low() { return (cpu.d[Avr::DDRB] & 1) && !(cpu.d[Avr::PORTB] & 1); }
    bool host_data_low() { return (cpu.d[Avr::DDRD] & 1) && !(cpu.d[Avr::PORTD] & 1); }
    void ps2_lines(bool &clk_low, bool &data_low) {
        clk_low = data_low = false;
        if (!rts || cpu.cyc < rts_t0) return;
        uint64_t e = cpu.cyc - rts_t0;
        uint64_t n = e / (2 * PS2_HALF), ph = e % (2 * PS2_HALF);
        clk_low = n < 11 && ph < PS2_HALF;
        data_low = e >= 10 * 2 * PS2_HALF - PS2_HALF / 2 && e < 11 * 2 * PS2_HALF;   // the ACK bit
    }
    void ps2_update() {
        if (rts) {
            if (host_clk_low()) { rts = false; inhibited = true; return; }   // host gave up
            if (cpu.cyc >= rts_t0 + 12 * 2 * PS2_HALF) { rts = false; kbq.push_back(0xFA); }
            return;
        }
        if (host_clk_low()) inhibited = true;
        else if (inhibited) {
            inhibited = false;
            if (host_data_low()) { rts = true; rts_t0 = cpu.cyc + 1600; }
        }
    }

    // ------------------------------------------------------------ memory card (25LC640)
    bool card_in = false, card_dirty = false;
    bool jumper = false;   // MEM_SELECT held high with no card in, as a jumper on the board does
    uint8_t card[8192];
    bool cs_low = false, wel = false;
    uint64_t card_busy = 0;   // a page write takes about 4 ms (5 ms at most)
    enum { CARD_IDLE, CARD_CMD, CARD_AH, CARD_AL, CARD_READ, CARD_WRITE, CARD_RDSR, CARD_SKIP } card_state = CARD_IDLE;
    bool card_writing = false;
    uint16_t card_addr = 0;
    int card_n = 0;

    uint8_t card_xfer(uint8_t b) {
        switch (card_state) {
        case CARD_CMD:
            switch (b) {
            case 0x06: wel = true; card_state = CARD_SKIP; break;
            case 0x04: wel = false; card_state = CARD_SKIP; break;
            case 0x05: card_state = CARD_RDSR; break;
            case 0x03: card_writing = false; card_state = CARD_AH; break;
            case 0x02: card_writing = true; card_state = CARD_AH; break;
            default: card_state = CARD_SKIP;
            }
            return 0xFF;
        case CARD_AH: card_addr = b << 8; card_state = CARD_AL; return 0xFF;
        case CARD_AL:
            card_addr |= b; card_n = 0;
            card_state = card_writing ? CARD_WRITE : CARD_READ;
            return 0xFF;
        case CARD_READ: { uint8_t v = card[card_addr & 0x1FFF]; card_addr++; return v; }
        case CARD_WRITE:
            if (wel && cpu.cyc >= card_busy) {   // writes wrap within a 32-byte page
                card[((card_addr & ~31) | ((card_addr + card_n) & 31)) & 0x1FFF] = b;
                card_n++; card_dirty = true;
            }
            return 0xFF;
        case CARD_RDSR: return (wel ? 0x02 : 0x00) | (cpu.cyc < card_busy ? 0x01 : 0x00);
        default: return 0xFF;
        }
    }

    // ------------------------------------------------------------ Board
    uint8_t ext_pins(int port, uint8_t &driven) override {
        if (port == 1 || port == 3) {
            bool clk_low, data_low;
            ps2_update();
            ps2_lines(clk_low, data_low);
            if (port == 1) {   // PB0: PS/2 clock; PB2: BUS_IRQ, pulled up unless the card pulls it down
                driven = 0x05;
                return (clk_low ? 0 : 1) | (colour_in && colour.irq_low() ? 0 : 4);
            }
            if (colour_in) {   // PD6: BUS_GPIO1, the card's ready
                driven = 0x43;
                return (data_low ? 0 : 1) | (card_in || jumper ? 2 : 0) | (colour.ready() ? 0x40 : 0);
            }
            driven = 0x03;                                                      // PD0: PS/2 data, PD1: MEM_SELECT
            return (data_low ? 0 : 1) | (card_in || jumper ? 2 : 0);
        }
        if (port == 2) {
            uint8_t v = 0;
            driven = 0;
            if (rtc_in) {   // PC2: the clock's SQW/OUT, open drain
                rtc.now = rtc_now();
                if (!rtc.sqw()) driven |= 0x04;
            }
            if (sound_in) {   // PC3: BUS_GPIO2, the sound chip's ready
                if (sound_run(), sound.ready()) v |= 0x08;
                driven |= 0x08;
            }
            return v;
        }
        driven = 0;
        return 0;
    }

    // ---- the DS1307 on I2C (PC0 SCL, PC1 SDA)
    Ds1307 rtc;
    bool rtc_in = false;
    double rtc_now() const { return cpu.cyc / (double)Avr::F_CPU; }
    bool twi_addr(Avr &, uint8_t sla) override { if (!rtc_in) return false; rtc.now = rtc_now(); return rtc.addr(sla); }
    bool twi_write(Avr &, uint8_t b) override { if (!rtc_in) return false; rtc.now = rtc_now(); return rtc.write(b); }
    uint8_t twi_read(Avr &, bool) override { if (!rtc_in) return 0xFF; rtc.now = rtc_now(); return rtc.read(); }
    void twi_stop(Avr &) override { if (rtc_in) { rtc.now = rtc_now(); rtc.stop(); } }
    // Set it to the PC's local time
    void rtc_from_pc() {
        time_t t = ::time(nullptr);
        struct tm lt = *localtime(&t);
        rtc.now = rtc_now();
        rtc.set(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec);
    }
    void pins_changed(Avr &a, int port) override {
        if (port == 3 && sound_in) {   // PD4: the sound chip's reset, held low to program it
            bool low = (a.d[Avr::DDRD] & 0x10) && !(a.d[Avr::PORTD] & 0x10);
            if (low != sound.in_reset) { sound_run(); sound.hold_reset(low); snd_spi.clear(); snd_unread = false; snd_sync(); }
        }
        if (port == 1) colour.ss_low = colour_in && bus_cs1_low();
        if (port == 1 && sound.ss_low != (sound_in && bus_cs2_low())) {
            if (sound_in) sound_run();
            sound.ss_low = sound_in && bus_cs2_low();
            sound.cpu.pin_change(1, sound.ss_low ? 0x04 : 0, sound.ss_low ? 0 : 0x04);
        }
        if (port == 1) {
            bool low = (a.d[Avr::DDRB] & 0x10) && !(a.d[Avr::PORTB] & 0x10);   // PB4: STORAGE chip select
            if (low != cs_low) {
                cs_low = low;
                if (low) card_state = CARD_CMD;
                else {
                    if (card_state == CARD_WRITE && card_n) { wel = false; card_busy = a.cyc + Avr::F_CPU / 250; }
                    card_state = CARD_IDLE;
                }
            }
        }
        if (port == 1 || port == 3) ps2_update();
    }
    uint8_t spi(Avr &a, uint8_t out) override {
        if (colour_in && (a.d[Avr::SPCR] & 0x40) && bus_cs1_low()) {
            // The card has the byte when its 8th bit is in: 8 SPI clocks from now
            static const int div[4] = {4, 16, 64, 128};
            int clk = div[a.d[Avr::SPCR] & 3] / ((a.d[Avr::SPSR] & 1) ? 2 : 1);
            colour_run();
            uint64_t in_at = colour.cpu.cyc + (uint64_t)8 * clk * 5 / 4;
            col_spi.push_back({in_at, out});
            // What the card shifts out meanwhile: what its firmware wrote to SPDR, else the
            // byte that came in before (the shift register's), as on the chip
            uint8_t back = colour.cpu.spi_slave_out;
            colour.cpu.spi_slave_out = out;
            colour.cpu.spi_slave_busy = in_at;
            return back;
        }
        if (sound_in && sound.in_reset && (a.d[Avr::SPCR] & 0x40)) {   // programming it
            static const int div[4] = {4, 16, 64, 128};
            int clk = div[a.d[Avr::SPCR] & 3] / ((a.d[Avr::SPSR] & 1) ? 2 : 1);
            return sound.isp_byte(out, a.cyc, Avr::F_CPU / clk);
        }
        if (sound_in && (a.d[Avr::SPCR] & 0x40) && bus_cs2_low() && !(sound_run(), sound.cpu.d[Avr::SPCR] & 0x40))
            return 0xFF;   // its SPI is off (a blank chip): nothing drives MISO, and the byte goes nowhere
        if (sound_in && (a.d[Avr::SPCR] & 0x40) && bus_cs2_low()) {
            static const int div[4] = {4, 16, 64, 128};
            int clk = div[a.d[Avr::SPCR] & 3] / ((a.d[Avr::SPSR] & 1) ? 2 : 1);
            sound_run();
            uint64_t in_at = sound.cpu.cyc + (uint64_t)8 * clk * (sound.clock_hz() / 1000) / (Avr::F_CPU / 1000);
            snd_spi.push_back({in_at, out});
            uint8_t back = sound.cpu.spi_slave_out;
            sound.cpu.spi_slave_out = out;
            sound.cpu.spi_slave_busy = in_at;
            return back;
        }
        if (!(a.d[Avr::SPCR] & 0x40) || !cs_low || !card_in) return 0xFF;
        return card_xfer(out);
    }

    // Speaker: the tone pin (PD7) averaged over each sample period.
    static constexpr int RATE = 44100;
    bool audio_on = false;
    bool trace = getenv("EMU_TRACE") != nullptr;
    void (*audio_out)(int16_t) = nullptr;
    uint64_t sample_no = 0, next_sample = 0;
    uint32_t acc_hi = 0, acc_n = 0;
    double acc_snd = 0;
    float dc = 0, snd_lp = 0;
    // EMU_TONES: each tone as it ends: from when timer 2 starts toggling the
    // speaker pin to when it stops, and the frequency from the pin's edges
    bool tone_log = getenv("EMU_TONES") != nullptr;
    bool spk_last = false, tone_on = false;
    uint64_t tone_start = 0, tone_edges = 0;
    bool tone_running() {
        return (cpu.d[Avr::DDRD] & 0x80) && (cpu.d[Avr::TCCR2B] & 7) && ((cpu.d[Avr::TCCR2A] >> 6) & 3);
    }
    void tone_end() {
        if (!tone_on) return;
        tone_on = false;
        double ms = (cpu.cyc - tone_start) * 1000.0 / Avr::F_CPU;
        printf("<TONE at %.3f s: %.1f ms, %.0f Hz>\n", tone_start / (double)Avr::F_CPU, ms,
               tone_edges / 2.0 / (ms / 1000.0));
    }
    bool speaker() {
        if (!(cpu.d[Avr::DDRD] & 0x80)) return false;
        return ((cpu.d[Avr::TCCR2A] >> 6) & 3) ? cpu.oc2a : (cpu.d[Avr::PORTD] & 0x80);
    }

    void tick(Avr &a, int n) override {
        if (colour_in) colour_run();
        if (sound_in) sound_run();
        if (!kbq.empty() && a.cyc >= kb_next && (a.d[Avr::UCSR0B] & 0x10)) {
            if (trace) fprintf(stderr, "%.3f kb %02X%s\n", a.cyc / 16e6, kbq.front(), a.rx.size() < 2 ? "" : " LOST");
            if (a.rx.size() < 2) a.rx.push_back(kbq.front()); else a.rx_overrun = true;
            kbq.pop_front();
            kb_next = a.cyc + Avr::F_CPU / 1000;
        }
        if (tone_log) {
            bool r = tone_running();
            if (r && !tone_on) { tone_on = true; tone_start = a.cyc; tone_edges = 0; }
            if (!r && tone_on) tone_end();
            bool s = speaker();
            if (s != spk_last) { spk_last = s; tone_edges++; }
        }
        if (audio_on) {
            acc_n += n;
            if (speaker()) acc_hi += n;
            if (sound_in) acc_snd += (sound.out() - 0.5) * n;
            if (a.cyc >= next_sample) {
                float x = acc_n ? (float)acc_hi / acc_n : 0;
                // the sound chip, through the main board's mixing filter (50k and 1 nF: 3.2 kHz)
                float y = acc_n ? (float)(acc_snd / acc_n) : 0;
                acc_hi = acc_n = 0; acc_snd = 0;
                snd_lp += (y - snd_lp) * 0.37f;
                dc += (x - dc) * 0.002f;   // remove the DC level the pin is left at
                float v = (x - dc) * 9000 + snd_lp * 18000;
                if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
                if (audio_out) audio_out((int16_t)v);
                sample_no++;
                next_sample = sample_no * Avr::F_CPU / RATE;
            }
        }
    }
    void audio_resync() { sample_no = cpu.cyc * RATE / Avr::F_CPU; next_sample = sample_no * Avr::F_CPU / RATE; acc_hi = acc_n = 0; acc_snd = 0; }

    // ------------------------------------------------------------ typist
    // Types text in. Before each new line it waits until BASIC is back at its
    // prompt (getln is on the stack) or until timeout, like a person would.
    // card: 0 pull it out, 1 put it in. On a wait item, card_ms after the wait starts,
    // so the card can be pulled out while the line typed before it is still running.
    struct Item { std::vector<uint8_t> codes; bool wait; uint32_t wait_ms = 0; int card = -1; uint32_t card_ms = 0; bool reset = false; int colour = -1; int card_switch = -1; int sound = -1; };
    uint64_t card_at = 0; bool card_to = false;
    std::deque<Item> typist;
    uint64_t type_next = 0, idle_since = 0, wait_start = 0, wait_polls = 0;
    bool was_idle = false, waiting = false, booted = false;   // booted: the first prompt has been seen
    uint64_t boot_cyc = 0;   // when the chips last started: at 0, or at an @reset

    // @reset: off and on again. Both chips start over; the EEPROM, the memory card and
    // the clock chip keep what they hold.
    void power_cycle() {
        cpu.reset();
        kbq.clear(); waiting = false;
        rts = inhibited = false; cs_low = false; card_state = CARD_IDLE;
        booted = was_idle = false; boot_cyc = cpu.cyc;
        if (colour_in) { colour.reset(); col_base_main = cpu.cyc; col_base_card = colour.cpu.cyc; col_spi.clear(); col_unread = false; }
        if (sound_in) { sound.reset(); snd_base_main = cpu.cyc; snd_base_card = sound.cpu.cyc; snd_spi.clear(); snd_unread = false; }
    }
    double wait_limit_s = 30.0;   // a last resort

    // BASIC is waiting for a line (at its prompt, or at an INPUT) while getln() runs.
    bool at_prompt() { return cpu.track_sp != 0; }
    void type_codes(std::function<void(Machine &)> f, bool wait = false) {
        std::deque<uint8_t> save; save.swap(kbq);
        f(*this);
        typist.push_back({std::vector<uint8_t>(kbq.begin(), kbq.end()), wait});
        kbq.swap(save);
    }
    void type_text(const std::string &text) {
        for (size_t i = 0; i < text.size(); i++) {
            char ch = text[i];
            if (ch == '\r') continue;
            if (ch == '\n') { type_codes([](Machine &m) { m.tap(0x5A); }); typist.push_back({{}, true}); continue; }
            type_char(ch);
        }
    }
    void type_char(char ch) {
        uint8_t code; bool shift;
        if (ch == 0x0B) type_codes([](Machine &m) { m.tap(0x75, true); });          // up arrow
        else if (ch == 0x1B) type_codes([](Machine &m) { m.tap(0x76); });           // Esc
        else if (ch == 0x08) type_codes([](Machine &m) { m.tap(0x66); });           // backspace
        else if (char_key(ch, code, shift)) type_codes([=](Machine &m) { m.tap(code, false, shift); });
    }
    // One step of a test script, in the vocabulary of tests/cases.py.
    void type_script_line(const std::string &l) {
        auto count = [&]() { size_t i = l.find(' '); return i == std::string::npos ? 1 : atoi(l.c_str() + i); };
        auto rep = [&](uint8_t code, bool ext, int n) { type_codes([=](Machine &m) { for (int i = 0; i < n; i++) m.tap(code, ext); }); };
        if (l.rfind("@wait ", 0) == 0) { typist.push_back({{}, false, (uint32_t)atoi(l.c_str() + 6)}); return; }
        if (l == "@card in" || l == "@card out") { typist.push_back({{}, false, 0, l == "@card in"}); return; }
        if (l.rfind("@card out ", 0) == 0 && !typist.empty() && typist.back().wait) {
            typist.back().card = 0; typist.back().card_ms = (uint32_t)atoi(l.c_str() + 10); return;
        }
        if (l == "@reset") { Item it{{}, false}; it.reset = true; typist.push_back(it); return; }
        if (l == "@colour out" || l == "@colour in") { Item it{{}, false}; it.colour = l == "@colour in"; typist.push_back(it); return; }
        if (l == "@sound out" || l == "@sound in") { Item it{{}, false}; it.sound = l == "@sound in"; typist.push_back(it); return; }
        if (l == "@card vga" || l == "@card tv") { Item it{{}, false}; it.card_switch = l == "@card vga"; typist.push_back(it); return; }
        if (l == "@esc") rep(0x76, false, 1);
        else if (l == "@up") rep(0x75, true, 1);
        else if (l == "@down") rep(0x72, true, 1);
        else if (l == "@enter") rep(0x5A, false, 1);
        else if (l == "@tab") rep(0x0D, false, 1);
        else if (l == "@pgup") rep(0x7D, true, 1);
        else if (l == "@pgdn") rep(0x7A, true, 1);
        else if (l.rfind("@left", 0) == 0) rep(0x6B, true, count());
        else if (l.rfind("@right", 0) == 0) rep(0x74, true, count());
        else if (l.rfind("@bs", 0) == 0) rep(0x66, false, count());
        else if (l.rfind("@key ", 0) == 0) { for (char ch : l.substr(5)) type_char(ch); }
        else { type_text(l + "\n"); return; }
        typist.push_back({{}, true});
    }

    // Called about once per emulated millisecond.
    void service() {
        if (card_at && cpu.cyc >= card_at) { card_in = card_to; card_at = 0; if (trace) fprintf(stderr, "%.3f card %s\n", cpu.cyc / 16e6, card_in ? "in" : "out"); }
        bool idle = at_prompt();
        if (idle && !was_idle) idle_since = cpu.cyc;
        if (idle || cpu.cyc - boot_cyc > 3 * Avr::F_CPU) booted = true;   // or 3 s on: the logo screen and autorun have no prompt
        was_idle = idle;
        // Nothing is typed before the first prompt, as a person would wait for it.
        if (!booted || typist.empty() || !kbq.empty() || cpu.cyc < type_next) return;
        Item &it = typist.front();
        if (it.reset) { typist.pop_front(); power_cycle(); return; }
        if (it.colour >= 0) { set_colour(it.colour); typist.pop_front(); return; }
        if (it.sound >= 0) { set_sound(it.sound); typist.pop_front(); return; }
        if (it.card_switch >= 0) { colour.vga = it.card_switch; typist.pop_front(); return; }   // the colour card's VGA / TV switch
        if (it.card >= 0 && !it.wait) { card_at = cpu.cyc | 1; card_to = it.card; typist.pop_front(); return; }
        if (it.wait_ms) {   // a fixed pause
            if (!waiting) { waiting = true; wait_start = cpu.cyc; }
            if (cpu.cyc - wait_start < (uint64_t)it.wait_ms * (Avr::F_CPU / 1000)) return;
            waiting = false;
            typist.pop_front();
            return;
        }
        if (it.wait) {
            if (!waiting) {
                waiting = true; wait_start = cpu.cyc; wait_polls = cpu.polls;
                if (it.card >= 0) { card_at = cpu.cyc + (uint64_t)it.card_ms * (Avr::F_CPU / 1000); card_to = it.card; }
            }
            uint64_t waited = cpu.cyc - wait_start;
            // Ready for the next line: back at the prompt (or an INPUT), or a running
            // program is reading the keyboard, as programs and the Esc check do.
            bool settled = idle && waited > Avr::F_CPU / 30 && cpu.cyc - idle_since > Avr::F_CPU / 50;
            bool polling = !idle && waited > Avr::F_CPU / 10 && cpu.polls - wait_polls > 5;
            if (!settled && !polling && waited < (uint64_t)(wait_limit_s * Avr::F_CPU)) return;
            waiting = false;
            typist.pop_front();
            if (getenv("EMU_SNAPS")) fprintf(stderr, "---- %.3f s, at prompt %d\n%s", cpu.cyc / 16e6, idle, screen_text().c_str());
            return;
        }
        for (uint8_t c : it.codes) kbq.push_back(c);
        typist.pop_front();
        // 2 ms between keys. With the colour card in, 25 ms, as a fast typist: on its screen a
        // key may wait 12 ms for the card's picture, while the TV's takes most of the CPU, so
        // keys typed far faster than a person can would fill the keyboard's buffer.
        type_next = cpu.cyc + Avr::F_CPU / (colour_in ? 40 : 500);
    }
};
