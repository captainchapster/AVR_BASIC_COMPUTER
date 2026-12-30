// AVR BASIC Computer emulator for Windows. Runs the real firmware (.elf) on an
// emulated ATmega1284p at 16 MHz, with the screen in a window, the PC keyboard
// as a PS/2 keyboard, and the speaker through the sound chip.
//
//   avremu [firmware.elf]                 open the window
//   avremu --headless [firmware.elf] < script
//                                         type a script, print the screen as text
//   --colour                              with the colour video card on the system bus
//                                         (card.elf, next to avremu.exe); in the window it is
//                                         in from the start, if card.elf is there
//   --colour-shot file.bmp                headless: the colour card's picture at the end
//   --sound                               with the sound chip on the system bus (sound.elf,
//                                         next to avremu.exe); in the window it is in from
//                                         the start, if sound.elf is there
//   --sound-blank                         headless: the sound chip new, with nothing in it, for
//                                         the main firmware to program at power-on
//   --sound-old                           headless: the sound chip with another build in it (a
//                                         byte of its data changed), for the firmware to update
//   EMU_WAV=file.wav                      headless: what the speaker played, as a WAV file
//
// Keys: F12 speed limit on/off, F11 reset, F9 insert/remove the memory card,
// F8 the MEM_SELECT jumper (pin 9 high even with the card out), F6 the colour card
// in/out (its screen then shows beside the TV's), F5 its VGA / TV switch, F4 the sound chip
// in/out, Ctrl+V paste text (or drop a .bas file).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <string>
#include <iostream>
#include <fstream>
#include <sstream>
#include "machine.h"

static Machine M;
static std::mutex mtx;
static std::atomic<bool> running{true}, turbo{false};
static std::atomic<int> speed_pct{0};
static HWND hwnd;
static std::string saves_dir;

// ------------------------------------------------------------ files
static std::string exe_dir() {
    char p[MAX_PATH];
    GetModuleFileNameA(nullptr, p, MAX_PATH);
    std::string s(p);
    return s.substr(0, s.find_last_of("\\/"));
}
static bool read_file(const std::string &path, void *buf, size_t n) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return false;
    bool ok = fread(buf, 1, n, f) == n;
    fclose(f);
    return ok;
}
static void write_file(const std::string &path, const void *buf, size_t n) {
    std::string tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    fwrite(buf, 1, n, f);
    fclose(f);
    MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}
// The clock chip's state, kept as its coin cell would: its time, against the PC's, and its RAM
struct RtcSave { char magic[4]; double t, pc; uint8_t halted, h12, dow_off, pad; uint8_t ram[64]; };
static double pc_seconds() {   // the PC's local time, in seconds from 2000-01-01
    time_t t = time(nullptr);
    struct tm lt = *localtime(&t);
    return Ds1307::days_from_civil(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday) * 86400.0 + lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec;
}
static void load_rtc() {
    RtcSave r = {};
    M.rtc.now = M.rtc_now();
    if (!read_file(saves_dir + "\\clock.bin", &r, sizeof r) || memcmp(r.magic, "RTC1", 4)) { M.rtc_from_pc(); return; }
    M.rtc.t0 = r.halted ? r.t : r.t + (pc_seconds() - r.pc);
    M.rtc.e0 = M.rtc.now;
    M.rtc.halted = r.halted; M.rtc.h12 = r.h12; M.rtc.dow_off = r.dow_off;
    memcpy(M.rtc.ram, r.ram, sizeof r.ram);
}
static void save_storage() {
    if (saves_dir.empty()) return;
    if (M.rtc.dirty) {
        RtcSave r = {{'R', 'T', 'C', '1'}};
        M.rtc.now = M.rtc_now();
        r.t = M.rtc.time(); r.pc = pc_seconds();
        r.halted = M.rtc.halted; r.h12 = M.rtc.h12; r.dow_off = M.rtc.dow_off;
        memcpy(r.ram, M.rtc.ram, sizeof r.ram);
        write_file(saves_dir + "\\clock.bin", &r, sizeof r);
        M.rtc.dirty = false;
    }
    if (M.cpu.eeprom_dirty) { write_file(saves_dir + "\\eeprom.bin", M.cpu.eeprom, sizeof M.cpu.eeprom); M.cpu.eeprom_dirty = false; }
    if (M.card_dirty) { write_file(saves_dir + "\\memory-card.bin", M.card, sizeof M.card); M.card_dirty = false; }
}

// ------------------------------------------------------------ headless
static uint64_t snd_samples = 0, snd_edges = 0, snd_loud = 0;
static int16_t snd_last = 0;
static std::vector<int16_t> wav;
static bool sound_blank = false, sound_old = false;
static bool wav_on = false;
static void audio_count(int16_t s) {
    if (wav_on) wav.push_back(s);
    snd_samples++;
    if (s > 1000 || s < -1000) snd_loud++;
    if ((s > 0) != (snd_last > 0)) snd_edges++;
    snd_last = s;
}

// The screen as a .bmp picture, 2 pixels wide and 2 high for each of the machine's.
static void save_bmp(const std::string &path) {
    const uint8_t *fb; int w, h;
    if (!M.screen(fb, w, h)) return;
    int W = w * 8 * 2, H = h * 2, row = W * 3;
    std::vector<uint8_t> img(54 + row * H);
    auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) img[at + i] = v >> (8 * i); };
    img[0] = 'B'; img[1] = 'M'; put32(2, img.size()); put32(10, 54); put32(14, 40);
    put32(18, W); put32(22, H); img[26] = 1; img[28] = 24;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t v = M.pixel(x / 2, h - 1 - y / 2) ? 235 : 0;
            uint8_t *p = &img[54 + y * row + x * 3]; p[0] = p[1] = p[2] = v;
        }
    write_file(path, img.data(), img.size());
}

// The colour card's picture as a .bmp: what a 4:3 TV shows, each line twice (520 x 576), or
// what a VGA monitor shows (256 x 480, a pixel of the picture each 1 x 2)
static void save_colour_bmp(const std::string &path) {
    const int w = M.colour.shown_w(), h = M.colour.shown_h(), dbl = M.colour.vga_now ? 1 : 2;
    int W = w, H = h * dbl, row = (W * 3 + 3) & ~3;
    std::vector<uint8_t> img(54 + row * H);
    auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) img[at + i] = v >> (8 * i); };
    img[0] = 'B'; img[1] = 'M'; put32(2, img.size()); put32(10, 54); put32(14, 40);
    put32(18, W); put32(22, H); img[26] = 1; img[28] = 24;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t c = M.colour.shown[(h - 1 - y / dbl) * w + x], r = 0, g = 0, b = 0;
            if (!(c & 0x80)) ColourCard::rgb(c & 15, r, g, b);
            uint8_t *p = &img[54 + y * row + x * 3]; p[0] = b; p[1] = g; p[2] = r;
        }
    write_file(path, img.data(), img.size());
}

static std::string card_elf() { return exe_dir() + "\\card.elf"; }
static std::string sound_elf() { return exe_dir() + "\\sound.elf"; }

static void save_wav(const std::string &path) {
    std::vector<uint8_t> h(44);
    auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) h[at + i] = v >> (8 * i); };
    auto put16 = [&](int at, uint16_t v) { h[at] = v; h[at + 1] = v >> 8; };
    uint32_t bytes = wav.size() * 2;
    memcpy(&h[0], "RIFF", 4); put32(4, 36 + bytes); memcpy(&h[8], "WAVEfmt ", 8);
    put32(16, 16); put16(20, 1); put16(22, 1); put32(24, Machine::RATE); put32(28, Machine::RATE * 2);
    put16(32, 2); put16(34, 16); memcpy(&h[36], "data", 4); put32(40, bytes);
    h.insert(h.end(), (uint8_t *)wav.data(), (uint8_t *)wav.data() + bytes);
    write_file(path, h.data(), h.size());
}

static int headless(const char *elf, double timeout_s, bool card, bool jumper, const std::string &shot,
                    bool colour, const std::string &colour_shot, bool sound) {
    std::string err = M.load_elf(elf);
    if (!err.empty()) { fprintf(stderr, "%s\n", err.c_str()); return 2; }
    if (colour) {
        err = M.colour.load_elf(card_elf().c_str());
        if (!err.empty()) { fprintf(stderr, "%s\n", err.c_str()); return 2; }
        M.set_colour(true);
    }
    if (sound) {
        err = M.sound.load_elf(sound_elf().c_str());
        if (!err.empty()) { fprintf(stderr, "%s\n", err.c_str()); return 2; }
        if (sound_blank) M.sound.blank();
        if (sound_old) M.sound.age();
        M.set_sound(true);
    }
    M.card_in = card;
    M.jumper = jumper;
    wav_on = getenv("EMU_WAV") != nullptr;
    if (getenv("EMU_SOUND") || wav_on) { M.audio_on = true; M.audio_out = audio_count; }
    if (getenv("EMU_WATCH")) M.cpu.watch = strtol(getenv("EMU_WATCH"), nullptr, 16);
    if (getenv("EMU_BRK")) M.cpu.brk = strtol(getenv("EMU_BRK"), nullptr, 16);
    if (getenv("EMU_BRK2")) M.cpu.brk2 = strtol(getenv("EMU_BRK2"), nullptr, 16);
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        M.type_script_line(line);
    }
    const uint64_t ms = Avr::F_CPU / 1000;
    uint64_t limit = (uint64_t)(timeout_s * Avr::F_CPU), done_at = 0;
    DWORD t0 = GetTickCount();
    while (M.cpu.cyc < limit) {
        M.cpu.run_until(M.cpu.cyc + ms);
        M.service();
        if (M.typist.empty() && M.kbq.empty() && M.cpu.rx.empty() && M.at_prompt()) {
            if (!done_at) done_at = M.cpu.cyc;
            if (M.cpu.cyc - done_at > 100 * ms) break;
        } else done_at = 0;
    }
    bool timed_out = M.cpu.cyc >= limit;
    if (M.tone_log) M.tone_end();
    printf("%s", M.screen_text().c_str());
    if (colour) printf("<COLOUR SCREEN>\n%s", M.colour.screen_text().c_str());
    if (!shot.empty()) save_bmp(shot);
    if (!colour_shot.empty()) save_colour_bmp(colour_shot);
    if (timed_out) printf("<TIMEOUT>\n");
    if (M.col_lost) printf("<COLOUR CARD LOST %u BYTES>\n", M.col_lost);   // sent before it read the one before
    if (M.snd_lost) printf("<SOUND CHIP LOST %u BYTES>\n", M.snd_lost);
    if (M.sound.programmed) printf("<SOUND CHIP PROGRAMMED: %d PAGES, FUSES %02X %02X %02X>\n", M.sound.programmed, M.sound.fuse[0], M.sound.fuse[1], M.sound.fuse[2]);
    if (wav_on) save_wav(getenv("EMU_WAV"));
    if (M.col_lost && getenv("EMU_DEBUG"))
        for (auto [t, pc] : M.col_lost_log) fprintf(stderr, "card lost a byte at its timer 1 count %d, pc %05X\n", t, pc);
    if (getenv("EMU_DEBUG")) fprintf(stderr, "typist %d kbq %d rx %d track_sp %04X track_pc %05X pc %05X sp %04X\n", (int)M.typist.size(), (int)M.kbq.size(), (int)M.cpu.rx.size(), M.cpu.track_sp, M.cpu.track_pc * 2, M.cpu.pc * 2, M.cpu.sp());
    if (getenv("EMU_SOUND"))
        printf("<SOUND %.2f s loud, %.0f Hz>\n", snd_loud / (double)Machine::RATE,
               snd_loud ? snd_edges / 2.0 / (snd_loud / (double)Machine::RATE) : 0.0);
    double secs = (GetTickCount() - t0) / 1000.0;
    if (getenv("EMU_STATS"))
        fprintf(stderr, "%.2f emulated s in %.2f s (%.0f%% of real speed)\n",
                M.cpu.cyc / (double)Avr::F_CPU, secs, secs > 0 ? 100 * M.cpu.cyc / (double)Avr::F_CPU / secs : 0);
    return 0;
}

// ------------------------------------------------------------ sound
static const int RING = 1 << 15;
static int16_t ring[RING];
static std::atomic<uint32_t> ring_w{0}, ring_r{0};
static void audio_push(int16_t s) {
    uint32_t w = ring_w.load(std::memory_order_relaxed);
    if (w - ring_r.load(std::memory_order_acquire) >= RING) return;
    ring[w % RING] = s;
    ring_w.store(w + 1, std::memory_order_release);
}
static void audio_thread() {
    WAVEFORMATEX fmt = {WAVE_FORMAT_PCM, 1, Machine::RATE, Machine::RATE * 2, 2, 16, 0};
    HWAVEOUT wo;
    if (getenv("EMU_MUTE")) return;   // no sound (the screen still runs at full speed)
    if (waveOutOpen(&wo, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) return;
    const int NB = 6, NS = 735;   // six buffers of 1/60 s
    static int16_t data[NB][NS];
    WAVEHDR hdr[NB] = {};
    for (int i = 0; i < NB; i++) {
        hdr[i].lpData = (LPSTR)data[i]; hdr[i].dwBufferLength = NS * 2;
        waveOutPrepareHeader(wo, &hdr[i], sizeof hdr[i]);
        hdr[i].dwFlags |= WHDR_DONE;
    }
    int16_t last = 0;
    while (running) {
        for (int i = 0; i < NB; i++) {
            if (!(hdr[i].dwFlags & WHDR_DONE)) continue;
            uint32_t r = ring_r.load(), w = ring_w.load();
            if (w - r > (uint32_t)Machine::RATE / 5) r = w - NS * 2;   // too far behind: catch up
            for (int k = 0; k < NS; k++) {
                if (r != w) last = ring[r++ % RING];
                else last = (int16_t)(last * 0.95f);
                data[i][k] = last;
            }
            ring_r.store(r);
            hdr[i].dwFlags &= ~WHDR_DONE;
            waveOutWrite(wo, &hdr[i], sizeof hdr[i]);
        }
        Sleep(3);
    }
    waveOutReset(wo);
    for (int i = 0; i < NB; i++) waveOutUnprepareHeader(wo, &hdr[i], sizeof hdr[i]);
    waveOutClose(wo);
}

// ------------------------------------------------------------ emulation
static void emu_thread() {
    timeBeginPeriod(1);
    LARGE_INTEGER freq, now;
    QueryPerformanceFrequency(&freq);
    auto seconds = [&]() { QueryPerformanceCounter(&now); return now.QuadPart / (double)freq.QuadPart; };
    const uint64_t ms = Avr::F_CPU / 1000;
    double base_t = seconds(), stat_t = base_t, save_t = base_t;
    uint64_t base_c = M.cpu.cyc, stat_c = base_c;
    bool was_turbo = false;
    while (running) {
        {
            std::lock_guard<std::mutex> lk(mtx);
            bool t = turbo;
            if (t != was_turbo) {
                was_turbo = t;
                M.audio_on = !t;
                M.audio_resync();
                base_t = seconds(); base_c = M.cpu.cyc;
            }
            if (t) {
                double end = seconds() + 0.015;
                while (seconds() < end) { M.cpu.run_until(M.cpu.cyc + ms); M.service(); }
            } else {
                uint64_t target = base_c + (uint64_t)((seconds() - base_t) * Avr::F_CPU);
                if (target > M.cpu.cyc + Avr::F_CPU / 10) {   // fell behind (PC too slow): don't try to catch up
                    base_t = seconds(); base_c = M.cpu.cyc; target = base_c + ms;
                }
                while (M.cpu.cyc < target) { M.cpu.run_until(std::min(target, M.cpu.cyc + ms)); M.service(); }
            }
            double t_now = seconds();
            if (t_now - stat_t >= 1.0) {
                speed_pct = (int)(100.0 * (M.cpu.cyc - stat_c) / Avr::F_CPU / (t_now - stat_t) + 0.5);
                stat_t = t_now; stat_c = M.cpu.cyc;
                PostMessage(hwnd, WM_APP, 0, 0);
            }
            if (t_now - save_t >= 2.0) { save_storage(); save_t = t_now; }
        }
        if (!turbo) Sleep(1);
    }
    std::lock_guard<std::mutex> lk(mtx);
    save_storage();
    timeEndPeriod(1);
}

// ------------------------------------------------------------ keyboard
// Windows reports set 1 scan codes; the PS/2 keyboard sends set 2.
static uint8_t set1_to_set2(uint8_t sc, bool ext, bool &ext2) {
    static const uint8_t plain[0x59] = {
        0x00, 0x76, 0x16, 0x1E, 0x26, 0x25, 0x2E, 0x36, 0x3D, 0x3E, 0x46, 0x45, 0x4E, 0x55, 0x66, 0x0D,
        0x15, 0x1D, 0x24, 0x2D, 0x2C, 0x35, 0x3C, 0x43, 0x44, 0x4D, 0x54, 0x5B, 0x5A, 0x14, 0x1C, 0x1B,
        0x23, 0x2B, 0x34, 0x33, 0x3B, 0x42, 0x4B, 0x4C, 0x52, 0x0E, 0x12, 0x5D, 0x1A, 0x22, 0x21, 0x2A,
        0x32, 0x31, 0x3A, 0x41, 0x49, 0x4A, 0x59, 0x7C, 0x11, 0x29, 0x58, 0x05, 0x06, 0x04, 0x0C, 0x03,
        0x0B, 0x83, 0x0A, 0x01, 0x09, 0x77, 0x7E, 0x6C, 0x75, 0x7D, 0x7B, 0x6B, 0x73, 0x74, 0x79, 0x69,
        0x72, 0x7A, 0x70, 0x71, 0x00, 0x00, 0x61, 0x78, 0x07};
    ext2 = false;
    if (!ext) return sc < sizeof plain ? plain[sc] : 0;
    ext2 = true;
    switch (sc) {
    case 0x48: return 0x75; case 0x50: return 0x72; case 0x4B: return 0x6B; case 0x4D: return 0x74;
    case 0x53: return 0x71; case 0x52: return 0x70; case 0x47: return 0x6C; case 0x4F: return 0x69;
    case 0x49: return 0x7D; case 0x51: return 0x7A; case 0x1C: return 0x5A; case 0x35: return 0x4A;
    case 0x1D: return 0x14; case 0x38: return 0x11;
    }
    return 0;
}
static bool held[2][256];

static void release_all() {
    std::lock_guard<std::mutex> lk(mtx);
    for (int e = 0; e < 2; e++)
        for (int c = 0; c < 256; c++)
            if (held[e][c]) { M.key(c, e, false); held[e][c] = false; }
}

static void paste(const std::string &text) {
    std::lock_guard<std::mutex> lk(mtx);
    M.type_text(text);
}

static void set_title() {
    char t[256];
    snprintf(t, sizeof t, "AVR BASIC Computer  -  %s %d%%   |   F12 speed limit   F11 reset   F9 memory card: %s   F8 jumper: %s   F7 clock: %s   F6 colour card: %s   F5 its switch: %s   F4 sound chip: %s   Ctrl+V paste",
             turbo ? "no speed limit:" : "real speed:", speed_pct.load(), M.card_in ? "in" : "out", M.jumper ? "on" : "off",
             M.rtc_in ? "in" : "out", !M.colour.loaded ? "not built" : M.colour_in ? "in" : "out",
             M.colour.vga ? "VGA" : "TV", !M.sound.loaded ? "not built" : M.sound_in ? "in" : "out");
    SetWindowTextA(hwnd, t);
}

// ------------------------------------------------------------ window
static const COLORREF FG = RGB(235, 240, 235);

// Draws w x h pixels of px into the largest rectangle of the given shape that fits in
// area (with a margin), and blacks out the rest of area.
static void blit(HDC dc, RECT area, const uint32_t *px, int w, int h, double aspect) {
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    int cw = area.right - area.left, ch = area.bottom - area.top;
    int dh = (int)(ch * 0.9), dw = (int)(dh * aspect);
    if (dw > cw * 0.92) { dw = (int)(cw * 0.92); dh = (int)(dw / aspect); }
    int dx = area.left + (cw - dw) / 2, dy = area.top + (ch - dh) / 2;
    RECT r;
    r = {area.left, area.top, area.right, dy}; FillRect(dc, &r, black);
    r = {area.left, dy + dh, area.right, area.bottom}; FillRect(dc, &r, black);
    r = {area.left, dy, dx, dy + dh}; FillRect(dc, &r, black);
    r = {dx + dw, dy, area.right, dy + dh}; FillRect(dc, &r, black);
    BITMAPINFO bi = {};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, dx, dy, dw, dh, 0, 0, w, h, px, &bi, DIB_RGB_COLORS, SRCCOPY);
}

static void paint_tv(HDC dc, RECT area) {
    static uint32_t px[256 * 256];
    int bw, h;
    const uint8_t *fb;
    if (!M.screen(fb, bw, h)) { FillRect(dc, &area, (HBRUSH)GetStockObject(BLACK_BRUSH)); return; }
    int w = bw * 8;
    uint32_t fg = (GetRValue(FG) << 16) | (GetGValue(FG) << 8) | GetBValue(FG);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            px[y * w + x] = (fb[y * bw + x / 8] & (0x80 >> (x & 7))) ? fg : 0;
    // TVout pixels on a PAL screen are about 1.39 times wider than they are tall.
    blit(dc, area, px, w, h, w * 1.385 / h);
}

// The colour card's screen: the whole of what a 4:3 TV or VGA monitor shows, border and all
static void paint_colour(HDC dc, RECT area) {
    const int w = M.colour.shown_w(), h = M.colour.shown_h();
    static uint32_t px[ColourCard::TV_COLS / 2 * ColourCard::VGA_ROWS], pal[16];
    if (!pal[15]) for (int c = 0; c < 16; c++) { uint8_t r, g, b; ColourCard::rgb(c, r, g, b); pal[c] = r << 16 | g << 8 | b; }
    for (int i = 0; i < w * h; i++) { uint8_t c = M.colour.shown[i]; px[i] = (c & 0x80) ? 0 : pal[c & 15]; }
    blit(dc, area, px, w, h, 4.0 / 3.0);
}

static void paint(HDC dc, RECT rc) {
    if (!M.colour_in) { paint_tv(dc, rc); return; }
    RECT l = rc, r = rc;
    l.right = r.left = rc.right / 2;
    paint_tv(dc, l);
    paint_colour(dc, r);
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER: InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        paint(dc, rc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_APP: set_title(); return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        if (wp == VK_F4 && (GetKeyState(VK_MENU) & 0x8000)) break;   // Alt+F4 still closes (F4 alone: the sound chip)
        if (wp == VK_F12 || wp == VK_F11 || wp == VK_F9 || wp == VK_F8 || wp == VK_F7 || wp == VK_F6 || wp == VK_F5 || wp == VK_F4) {
            if (!down || (lp & (1 << 30))) return 0;
            if (wp == VK_F12) turbo = !turbo;
            else {
                std::lock_guard<std::mutex> lk(mtx);
                if (wp == VK_F11) { M.reset(); memset(held, 0, sizeof held); }
                else if (wp == VK_F9) M.card_in = !M.card_in;
                else if (wp == VK_F6) M.set_colour(!M.colour_in);
                else if (wp == VK_F5) M.colour.vga = !M.colour.vga;   // the card changes over within a few frames
                else if (wp == VK_F4) M.set_sound(!M.sound_in);
                else if (wp == VK_F7) M.rtc_in = !M.rtc_in;
                else M.jumper = !M.jumper;
            }
            set_title();
            return 0;
        }
        if (wp == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (down && OpenClipboard(h)) {
                if (HANDLE cb = GetClipboardData(CF_TEXT)) {
                    if (const char *t = (const char *)GlobalLock(cb)) { std::string s(t); GlobalUnlock(cb); CloseClipboard(); paste(s); return 0; }
                }
                CloseClipboard();
            }
            return 0;
        }
        bool ext2;
        uint8_t sc = (lp >> 16) & 0xFF;
        bool ext = (lp >> 24) & 1;
        if (!sc) {   // some tools send keys without a scan code
            sc = MapVirtualKeyA((UINT)wp, MAPVK_VK_TO_VSC);
            ext = wp == VK_UP || wp == VK_DOWN || wp == VK_LEFT || wp == VK_RIGHT || wp == VK_DELETE ||
                  wp == VK_HOME || wp == VK_END || wp == VK_PRIOR || wp == VK_NEXT || wp == VK_INSERT;
        }
        uint8_t code = set1_to_set2(sc, ext, ext2);
        if (code) {
            std::lock_guard<std::mutex> lk(mtx);
            M.key(code, ext2, down);
            held[ext2][code] = down;
        }
        return 0;
    }
    case WM_CHAR: case WM_SYSCHAR: return 0;
    case WM_KILLFOCUS: release_all(); return 0;
    case WM_DROPFILES: {
        char path[MAX_PATH];
        if (DragQueryFileA((HDROP)wp, 0, path, MAX_PATH)) {
            std::ifstream f(path, std::ios::binary);
            std::stringstream ss; ss << f.rdbuf();
            paste(ss.str());
        }
        DragFinish((HDROP)wp);
        return 0;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProc(h, msg, wp, lp);
}

static int gui(const char *elf, const std::string &type_file, bool colour) {
    std::string err = M.load_elf(elf);
    if (!err.empty()) {
        MessageBoxA(nullptr, (err + "\n\nBuild it first: python emulator\\build.py").c_str(), "AVR BASIC Computer", MB_ICONERROR);
        return 2;
    }
    if (M.colour.load_elf(card_elf().c_str()).empty() && colour) M.set_colour(true);
    if (M.sound.load_elf(sound_elf().c_str()).empty() && colour) M.set_sound(true);
    std::string ed = exe_dir();
    saves_dir = ed.substr(0, ed.find_last_of("\\/")) + "\\saves";
    CreateDirectoryA(saves_dir.c_str(), nullptr);
    read_file(saves_dir + "\\eeprom.bin", M.cpu.eeprom, sizeof M.cpu.eeprom);
    read_file(saves_dir + "\\memory-card.bin", M.card, sizeof M.card);
    M.rtc_in = true;   // the Rev 2 board's clock; F7 takes it out
    load_rtc();
    M.audio_on = true;
    M.audio_out = audio_push;
    if (!type_file.empty()) {
        std::ifstream f(type_file, std::ios::binary);
        std::stringstream ss; ss << f.rdbuf();
        M.type_text(ss.str());
    }

    SetProcessDPIAware();
    HINSTANCE inst = GetModuleHandle(nullptr);
    WNDCLASSA wc = {};
    wc.lpfnWndProc = wndproc; wc.hInstance = inst; wc.lpszClassName = "AvrBasicEmu";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassA(&wc);
    RECT r = {0, 0, M.colour_in ? 1600 : 960, M.colour_in ? 640 : 760};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    hwnd = CreateWindowA("AvrBasicEmu", "AVR BASIC Computer", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                         r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
    DragAcceptFiles(hwnd, TRUE);
    ShowWindow(hwnd, SW_SHOW);
    set_title();
    SetTimer(hwnd, 1, 16, nullptr);

    std::thread emu(emu_thread), snd(audio_thread);
    MSG m;
    while (GetMessage(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessage(&m); }
    running = false;
    emu.join(); snd.join();
    return 0;
}

int main(int argc, char **argv) {
    std::string elf = exe_dir() + "\\firmware.elf", type_file, shot;
    bool hl = false, card = false, jumper = false, colour = false, sound = false;
    std::string colour_shot, rtc;
    double timeout = 120;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--headless") hl = true;
        else if (a == "--card") card = true;
        else if (a == "--jumper") jumper = true;
        else if (a == "--colour") colour = true;
        else if (a == "--sound") sound = true;
        else if (a == "--sound-blank") sound = sound_blank = true;
        else if (a == "--sound-old") sound = sound_old = true;
        else if (a == "--hold-key") M.hold_key = true;
        else if (a == "--card-tv") M.colour.vga = false;   // the colour card's switch at TV (15 kHz)
        else if (a == "--colour-shot" && i + 1 < argc) colour_shot = argv[++i];
        else if (a == "--rtc" && i + 1 < argc) rtc = argv[++i];
        else if (a == "--timeout" && i + 1 < argc) timeout = atof(argv[++i]);
        else if (a == "--shot" && i + 1 < argc) shot = argv[++i];
        else if (a.size() > 4 && _stricmp(a.c_str() + a.size() - 4, ".elf") == 0) elf = a;
        else type_file = a;   // a program to type in once BASIC is ready
    }
    if (hl) {
        // A window program has no console of its own: use the one it was started from.
        if (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_UNKNOWN && AttachConsole(ATTACH_PARENT_PROCESS)) {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
            if (GetFileType(GetStdHandle(STD_INPUT_HANDLE)) == FILE_TYPE_UNKNOWN) freopen("CONIN$", "r", stdin);
        }
        if (!rtc.empty()) {   // the clock chip: "now" (the PC's time), or a time to start from
            M.rtc_in = true;
            int y, mo, d, h, mi, s;
            if (rtc == "now") M.rtc_from_pc();
            else if (sscanf(rtc.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) == 6) M.rtc.set(y, mo, d, h, mi, s);
            else { fprintf(stderr, "--rtc takes now or YYYY-MM-DDTHH:MM:SS\n"); return 2; }
        }
        return headless(elf.c_str(), timeout, card, jumper, shot, colour || !colour_shot.empty(), colour_shot, sound);
    }
    M.card_in = card;
    M.jumper = jumper;
    return gui(elf.c_str(), type_file, true);   // the colour card is in, if it is built
}
