// The sound chip (hardware/rev2/sound): its ATmega328P at 20 MHz. The chip's sound is
// timer 0's PWM on OC0A (PD6), smoothed by two RC stages: here, the PWM's duty, 0-1, which is
// the level the RC stages settle to. It is an SPI slave on its SS (PB2, BUS_CS2), and drives
// BUS_GPIO2 (PD7) high when it is ready for a byte.
//
// Used by the main emulator (machine.h: the chip on the main board, on the same SPI as the system bus).
#pragma once
#include "avr.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

struct SoundCard : Board {
    static constexpr uint32_t F_CPU = 20000000;

    Avr cpu;
    bool loaded = false;
    bool ss_low = false;          // BUS_CS2 from the main computer

    SoundCard() { cpu.board = this; cpu.m328 = true; cpu.reset(); }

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

    void reset() { cpu.reset(); }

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
