// The sound chip (hardware/rev2/sound): its ATmega328P, clocked by the main CPU's 16 MHz
// crystal. The chip's sound is timer 0's PWM on OC0A (PD6), smoothed by an RC stage: here,
// the PWM's duty, 0-1, which is the level the RC stage settles to. It is an SPI slave on its SS (PB2, BUS_CS2), and drives
// BUS_GPIO2 (PD7) high when it is ready for a byte.
//
// The main CPU holds its reset low with PD4 to program it: then it is in the AVR's serial
// programming mode, as the datasheet has it (chip erase, the page buffer, fuses, signature,
// the busy poll). Its clock comes from its fuses: the CPU's 16 MHz with an external clock
// or a crystal, else the internal 8 MHz RC (1 MHz with CKDIV8, as a new chip comes). An SPI
// clock over a quarter of that garbles the bytes, as on the chip.
//
// Used by the main emulator (machine.h: the chip on the main board, on the same SPI as the system bus).
#pragma once
#include "avr.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

struct SoundCard : Board {
    static constexpr uint32_t F_CPU = 16000000;   // the main CPU's clock

    Avr cpu;
    bool loaded = false;
    bool ss_low = false;          // BUS_CS2 from the main computer
    uint8_t fuse[3] = {0xE0, 0xD9, 0xFD};   // low, high, extended: as the main computer sets them
    bool in_reset = false;        // held by the main CPU's PD4
    bool prog = false;            // in serial programming mode
    uint8_t isp_in[4] = {}; int isp_n = 0;
    uint16_t page[64];            // the page buffer, 64 words
    uint64_t busy_until = 0;      // in the main CPU's cycles
    int programmed = 0;           // pages written, for the tests

    SoundCard() { cpu.board = this; cpu.m328 = true; cpu.reset(); for (auto &w : page) w = 0xFFFF; }

    // A new chip, as it comes: nothing in its flash, its fuses at the factory's
    void blank() {
        for (int i = 0; i < 0x4000; i++) cpu.flash[i] = 0xFFFF;
        fuse[0] = 0x62; fuse[1] = 0xD9; fuse[2] = 0xFF;
        loaded = true;
        reset();
    }

    // Another build, as far as the main firmware's CRC can tell: the last word of the
    // firmware changed (the start value of a variable, so it still runs)
    void age() {
        int last = 0;
        for (int i = 0; i < 0x4000; i++) if (cpu.flash[i] != 0xFFFF) last = i;
        cpu.flash[last] ^= 0x0100;
    }

    // The chip's clock, from its low fuse
    uint32_t clock_hz() const {
        uint8_t sel = fuse[0] & 0x0F;
        uint32_t f = sel == 2 ? 8000000 : sel == 3 ? 128000 : F_CPU;
        return (fuse[0] & 0x80) ? f : f / 8;
    }

    // RESET held low (true) or let go
    void hold_reset(bool low) {
        if (low == in_reset) return;
        in_reset = low;
        prog = false; isp_n = 0;
        cpu.reset();               // its pins go to inputs; let go, it starts again
    }

    // A byte from the main CPU while RESET is held: what the chip shifts back out. now is
    // the main CPU's cycle count, sck_hz the SPI clock.
    uint8_t isp_byte(uint8_t in, uint64_t now, uint32_t sck_hz) {
        if ((uint64_t)sck_hz * 4 > clock_hz()) { isp_n = 0; return 0xFF; }   // too fast for it
        uint8_t out = isp_n ? isp_in[isp_n - 1] : 0;   // the byte before, shifted through
        isp_in[isp_n++] = in;
        uint8_t *b = isp_in;
        if (isp_n == 4) {
            isp_n = 0;
            if (!prog) { if (b[0] == 0xAC && b[1] == 0x53) prog = true; return out; }
            bool busy = now < busy_until;
            uint16_t wa = b[1] << 8 | b[2];
            switch (b[0]) {
            case 0xF0: return busy ? 1 : 0;
            case 0x30: return b[2] == 0 ? 0x1E : b[2] == 1 ? 0x95 : b[2] == 2 ? 0x0F : 0xFF;
            case 0x50: return b[1] == 0x08 ? (fuse[2] | 0xF8) : fuse[0];
            case 0x58: return b[1] == 0x08 ? fuse[1] : 0xFF;
            case 0x20: return cpu.flash[wa & 0x3FFF] & 0xFF;
            case 0x28: return cpu.flash[wa & 0x3FFF] >> 8;
            case 0x40: page[b[2] & 63] = (page[b[2] & 63] & 0xFF00) | b[3]; return out;
            case 0x48: page[b[2] & 63] = (page[b[2] & 63] & 0x00FF) | b[3] << 8; return out;
            }
            if (busy) return out;   // a write while it is still busy: lost
            if (b[0] == 0x4C) {
                uint16_t at = wa & 0x3FC0;
                for (int i = 0; i < 64; i++) { cpu.flash[at + i] &= page[i]; page[i] = 0xFFFF; }
                busy_until = now + F_CPU * 45 / 10000; programmed++;   // 4.5 ms
            } else if (b[0] == 0xAC) {
                if (b[1] == 0x80) { for (int i = 0; i < 0x4000; i++) cpu.flash[i] = 0xFFFF; busy_until = now + F_CPU * 9 / 1000; }
                else if (b[1] == 0xA0) fuse[0] = b[3];
                else if (b[1] == 0xA8) fuse[1] = b[3];
                else if (b[1] == 0xA4) fuse[2] = b[3];
                if (b[1] >= 0xA0) busy_until = now + F_CPU * 45 / 10000;
            }
            return out;
        }
        if (isp_n == 3 && !prog) return b[1];   // the echo of 0x53
        return out;
    }

    // Loads the chip's firmware. Returns an error, or "".
    std::string load_elf(const char *path) {
        FILE *f = fopen(path, "rb");
        if (!f) return std::string("can't open ") + path;
        std::vector<uint8_t> b; uint8_t buf[65536]; size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
        fclose(f);
        auto u16 = [&](size_t o) { return (uint32_t)(b[o] | b[o + 1] << 8); };
        auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
        if (b.size() < 52 || memcmp(b.data(), "\x7f" "ELF", 4) || u16(18) != 0x53) return std::string(path) + " is not an AVR ELF file";
        uint32_t phoff = u32(28); int phnum = u16(44);
        for (int i = 0; i < phnum; i++) {
            size_t p = phoff + i * 32;
            uint32_t type = u32(p), off = u32(p + 4), paddr = u32(p + 12), filesz = u32(p + 16);
            if (type != 1 || paddr >= 0x800000 || !filesz) continue;
            for (uint32_t k = 0; k < filesz && paddr + k < 0x8000; k++) {
                uint32_t a = paddr + k; uint16_t &w = cpu.flash[a >> 1];
                w = (a & 1) ? (w & 0x00FF) | b[off + k] << 8 : (w & 0xFF00) | b[off + k];
            }
        }
        loaded = true;
        reset();
        return "";
    }

    void reset() { cpu.reset(); in_reset = prog = false; isp_n = 0; }

    bool ready() { return cpu.d[Avr::PORTD] & cpu.d[Avr::DDRD] & 0x80; }   // BUS_GPIO2 (PD7)

    // The level on the chip's output, 0-1: the PWM's duty while timer 0 drives OC0A
    double out() {
        if (!(cpu.d[Avr::DDRD] & 0x40)) return 0.5;
        if (((cpu.d[Avr::TCCR0A] >> 6) & 3) == 2 && (cpu.d[Avr::TCCR0B] & 7))
            return (cpu.d[Avr::OCR0A] + 1) / 256.0;
        return (cpu.d[Avr::PORTD] & 0x40) ? 1.0 : 0.0;
    }

    // ---- Board
    uint8_t ext_pins(int port, uint8_t &driven) override {
        if (port == 1) { driven = 0x04; return ss_low ? 0 : 0x04; }   // PB2: SS
        driven = 0; return 0;
    }
    void pins_changed(Avr &, int) override {}
    uint8_t spi(Avr &, uint8_t) override { return 0xFF; }   // the chip is never a master
    void tick(Avr &, int) override {}
};
