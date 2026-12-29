// The DS1307 real-time clock on the Rev 2 board: I2C address 0x68, 64 registers.
// 0-6 are the time and date in BCD (seconds with the clock-halt bit CH on top, minutes,
// hours, day of the week 1-7, date, month, year 00-99), 7 the square-wave control, and
// 8-63 are RAM that its coin cell keeps. As on the chip, the time registers are copied
// when a transfer starts, so a read can't see them change part way, and a time written
// starts at the stop. Writing the seconds restarts the second.
//
// Used by the emulator (machine.h) and the PC test rig (tests/host/main.cpp). Nothing here
// knows about the AVR: the caller sets `now`, its own time in seconds, before each call.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

struct Ds1307 {
    uint8_t ram[64] = {};    // 7: control, 8-63: RAM (0-6 come from the time below)
    double t0 = 0;           // the clock's time when `now` was e0: seconds from 2000-01-01 00:00
    double e0 = 0;
    bool halted = false;     // CH set: the oscillator is stopped and the time stands still
    bool h12 = false;        // the hours register is in 12-hour form
    uint8_t dow_off = 0;     // the day of the week is the chip's own count: its offset from the true one
    double now = 0;

    // ---- the date
    static int64_t days_from_civil(int y, int m, int d) {   // days from 2000-01-01
        y -= m <= 2;
        int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
        int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
        int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return (int64_t)era * 146097 + doe - 730425;
    }
    static void civil(int64_t z, int &y, int &m, int &d) {
        z += 730425;
        int64_t era = (z >= 0 ? z : z - 146096) / 146097;
        int doe = (int)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        int doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
        d = doy - (153 * mp + 2) / 5 + 1;
        m = mp < 10 ? mp + 3 : mp - 9;
        y = (int)(yoe + era * 400) + (m <= 2);
    }
    static uint8_t bcd(int v) { return (uint8_t)(v / 10 << 4 | v % 10); }
    static int bin(uint8_t v) { return (v >> 4) * 10 + (v & 15); }

    double time() const { return halted ? t0 : t0 + (now - e0); }

    // Set the clock, e.g. from the PC's: year 2000-2099
    void set(int y, int mo, int d, int h, int mi, double s) {
        t0 = days_from_civil(y, mo, d) * 86400.0 + h * 3600 + mi * 60 + s;
        e0 = now; halted = false; dow_off = 0;
    }

    void regs(uint8_t *r) const {
        double t = time();
        int64_t s = (int64_t)floor(t), days = s / 86400;
        int secs = (int)(s % 86400), y, m, d;
        civil(days, y, m, d);
        int h = secs / 3600;
        r[0] = bcd(secs % 60) | (halted ? 0x80 : 0);
        r[1] = bcd(secs / 60 % 60);
        if (h12) { int hh = h % 12 ? h % 12 : 12; r[2] = 0x40 | (h >= 12 ? 0x20 : 0) | bcd(hh); }
        else r[2] = bcd(h);
        r[3] = (uint8_t)(((days + 6) % 7 + dow_off) % 7 + 1);   // 2000-01-01 was a Saturday, 7
        r[4] = bcd(d); r[5] = bcd(m); r[6] = bcd(y % 100);
    }

    // ---- the transfer
    uint8_t latch[7] = {}, ptr = 0;
    int state = 0;           // 0 idle, 1 addressed for writing (next: the pointer), 2 writing, 3 reading
    bool wrote = false, wrote_sec = false;

    bool addr(uint8_t sla) {   // the address byte after a START: true if the chip answers
        commit();
        if ((sla >> 1) != 0x68) { state = 0; return false; }
        regs(latch);
        state = (sla & 1) ? 3 : 1;
        return true;
    }
    bool dirty = false;      // something was written since this was last cleared (to save it)
    bool write(uint8_t b) {
        if (state == 1) { ptr = b & 63; state = 2; return true; }
        if (state != 2) return false;
        dirty = true;
        if (ptr < 7) { latch[ptr] = b; wrote = true; wrote_sec |= ptr == 0; }
        else ram[ptr] = b;
        ptr = (ptr + 1) & 63;
        return true;
    }
    uint8_t read() {
        uint8_t v = ptr < 7 ? latch[ptr] : ram[ptr];
        ptr = (ptr + 1) & 63;
        return v;
    }
    void stop() { commit(); state = 0; }

    void commit() {
        if (!wrote) return;
        double frac = wrote_sec ? 0 : time() - floor(time());
        h12 = latch[2] & 0x40;
        int h = h12 ? bin(latch[2] & 0x1F) % 12 + ((latch[2] & 0x20) ? 12 : 0) : bin(latch[2] & 0x3F);
        int y = 2000 + bin(latch[6]), m = bin(latch[5] & 0x1F), d = bin(latch[4] & 0x3F);
        if (m < 1) m = 1;
        if (m > 12) m = 12;
        if (d < 1) d = 1;
        t0 = days_from_civil(y, m, d) * 86400.0 + h * 3600 + bin(latch[1] & 0x7F) * 60 + bin(latch[0] & 0x7F) + frac;
        e0 = now;
        halted = latch[0] & 0x80;
        int64_t days = days_from_civil(y, m, d);
        dow_off = (uint8_t)((((latch[3] & 7) - 1 - (days + 6) % 7) % 7 + 7) % 7);
        wrote = wrote_sec = false;
    }

    // SQW/OUT, an open-drain output: false while it pulls the line low
    bool sqw() const {
        uint8_t c = ram[7];
        if (!(c & 0x10)) return c & 0x80;   // SQWE off: the OUT bit
        static const double hz[4] = {1, 4096, 8192, 32768};
        double t = time() * hz[c & 3];
        return t - floor(t) < 0.5;
    }
};
