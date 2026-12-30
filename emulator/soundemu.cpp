// The sound chip's firmware on its own, with timing checks: soundemu sound.elf out.wav
//
// It sends the chip a test (the four voices: a chord on three, noise on the fourth, then a
// tune) at the main computer's top speed, a byte every 14 us, waiting while the chip's ready
// line is low, as the main computer does. It reports how much of the chip's time the
// sample interrupt takes (under half the time between samples: bytes coming in fast must
// not hold it up so long that the next sample starts on top of it), how long a byte waits before the chip reads it (it must read
// each before the next comes, 224 cycles later), whether any byte was lost, and the
// stop pulse; and writes what the chip played, at the sample rate, to out.wav.
// Used by hardware/rev2/sound/firmware/run.py.
#include "soundcard.h"
#include <cstdio>
#include <cstdlib>
#include <map>

static std::map<std::string, std::pair<uint32_t, uint32_t>> syms(const char *path) {
    std::map<std::string, std::pair<uint32_t, uint32_t>> out;
    FILE *f = fopen(path, "rb");
    if (!f) return out;
    std::vector<uint8_t> b; uint8_t buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
    fclose(f);
    auto u16 = [&](size_t o) { return (uint32_t)(b[o] | b[o + 1] << 8); };
    auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
    uint32_t shoff = u32(32); int shnum = u16(48), shent = u16(46);
    for (int i = 0; i < shnum; i++) {
        size_t s = shoff + i * shent;
        if (u32(s + 4) != 2) continue;
        uint32_t off = u32(s + 16), size = u32(s + 20), link = u32(s + 24);
        uint32_t stroff = u32(shoff + link * shent + 16);
        for (uint32_t e = off; e + 16 <= off + size; e += 16)
            out[(const char *)&b[stroff + u32(e)]] = {u32(e + 4), u32(e + 8)};
    }
    return out;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "soundemu sound.elf out.wav\n"); return 2; }
    SoundCard card;
    std::string err = card.load_elf(argv[1]);
    if (!err.empty()) { fprintf(stderr, "%s\n", err.c_str()); return 2; }
    auto sy = syms(argv[1]);
    if (!sy.count("__vector_11")) { fprintf(stderr, "no sample interrupt (__vector_11) in %s\n", argv[1]); return 2; }
    uint32_t isr_lo = sy["__vector_11"].first / 2, isr_hi = isr_lo + sy["__vector_11"].second / 2;
    Avr &c = card.cpu;
    const uint64_t MS = SoundCard::F_CPU / 1000;   // the chip runs on the main CPU's 16 MHz
    const uint64_t RATE_CYCLES = 819;             // a sample every 819 cycles, as in the firmware

    // The test, as BASIC would send it
    std::vector<uint8_t> tx;
    auto note = [&](int cmd, int v, int f, int ms, int vol) { for (int b : {cmd, v, f & 255, f >> 8, ms & 255, ms >> 8, vol}) tx.push_back(b); };
    auto env = [&](int v, int w, int a, int d, int s, int r) { for (int b : {3, v, w, a & 255, a >> 8, d & 255, d >> 8, s, r & 255, r >> 8}) tx.push_back(b); };
    auto play = [&](int v, const char *t) { tx.push_back(4); tx.push_back(v); tx.push_back(strlen(t)); for (const char *p = t; *p; p++) tx.push_back(*p); };
    env(0, 0, 5, 300, 8, 200); env(1, 1, 5, 300, 8, 200); env(2, 2, 5, 300, 8, 200); env(3, 3, 1, 80, 0, 50);
    note(1, 0, 262, 600, 12); note(1, 1, 330, 600, 12); note(1, 2, 392, 600, 12);
    for (int i = 0; i < 6; i++) note(1, 3, 3000, 100, 10);
    // far more notes than voice 0's queue holds: its buffer fills, and the chip makes the main
    // computer wait on its ready line
    for (int i = 0; i < 10; i++) play(0, "T200 O5 L16 CDEFGABAGFEDC R8");

    const uint64_t BYTE = 14 * MS / 1000; // cycles between bytes (14 us: snd_xfer waits 10 us after each)
    size_t sent = 0;
    uint64_t next = c.cyc + MS * 10;      // after 10 ms of start-up
    uint64_t isr_cycles = 0, isr_start = 0, isr_max = 0, isr_n = 0, latency_max = 0, waited = 0;
    bool in_isr = false;
    uint64_t byte_in = 0; bool unread = false; uint32_t lost = 0;
    std::vector<int16_t> wav;
    uint64_t next_sample = 0;
    const uint64_t end = MS * 6000;       // 6 s
    bool stopped = false; uint64_t stop_at = 0;
    while (c.cyc < end) {
        // the stop pulse, 5.5 s in, in the middle of the tune: the chip must be quiet a few ms later
        if (!stopped && c.cyc >= MS * 5500) {
            stopped = true; stop_at = c.cyc;
            card.ss_low = true; c.pin_change(1, 0x04, 0);
            c.run_until(c.cyc + 200);
            card.ss_low = false; c.pin_change(1, 0, 0x04);
        }
        if (sent < tx.size() && c.cyc >= next && !stopped) {
            if (!card.ready()) { waited++; next = c.cyc + 20; }
            else {
                if (unread) lost++;
                card.ss_low = true; c.pin_change(1, 0x04, 0);
                c.spi_slave_byte(tx[sent++]);
                card.ss_low = false; c.pin_change(1, 0, 0x04);
                byte_in = c.cyc; unread = true;
                next = c.cyc + BYTE;
            }
        }
        c.last_io_read = 0;
        c.step();
        if (unread && c.last_io_read == Avr::SPDR) { unread = false; latency_max = std::max(latency_max, c.cyc - byte_in); }
        bool now = c.pc >= isr_lo && c.pc < isr_hi;
        if (now && !in_isr) { isr_start = c.cyc; in_isr = true; }
        if (!now && in_isr) { in_isr = false; uint64_t d = c.cyc - isr_start; isr_cycles += d; isr_max = std::max(isr_max, d); isr_n++; }
        if (c.cyc >= next_sample) { wav.push_back((int16_t)((card.out() - 0.5) * 50000)); next_sample += RATE_CYCLES; }
    }
    // the last 300 ms, after the stop: quiet?
    int loud_after = 0;
    for (size_t i = wav.size() - 5800; i < wav.size(); i++) if (abs(wav[i]) > 300) loud_after++;

    printf("sample interrupt: %llu runs, %.1f%% of the chip's time, %llu cycles at most (of %llu)\n",
           (unsigned long long)isr_n, 100.0 * isr_cycles / c.cyc, (unsigned long long)isr_max, (unsigned long long)RATE_CYCLES);
    printf("bytes: %zu of %zu sent, the longest before the chip read one %llu cycles (the next comes after %llu), %u lost\n",
           sent, tx.size(), (unsigned long long)latency_max, (unsigned long long)BYTE, lost);
    printf("waited for the chip's ready line: %.0f ms; after the stop: %s\n", waited * 20.0 / MS,
           loud_after ? "still sounding" : "quiet");
    // the WAV, at the chip's sample rate
    FILE *f = fopen(argv[2], "wb");
    if (f) {
        uint32_t rate = 19536, bytes = wav.size() * 2;
        auto w32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
        auto w16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
        fwrite("RIFF", 1, 4, f); w32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f); w32(16); w16(1); w16(1);
        w32(rate); w32(rate * 2); w16(2); w16(16); fwrite("data", 1, 4, f); w32(bytes);
        fwrite(wav.data(), 2, wav.size(), f);
        fclose(f);
    }
    bool ok = !lost && isr_max < RATE_CYCLES / 2 && latency_max < BYTE && !loud_after && sent == tx.size() && waited;
    printf("%s\n", ok ? "ALL OK" : "PROBLEMS");
    return ok ? 0 : 1;
}
