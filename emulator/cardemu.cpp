// The colour video card on an emulated ATmega1284P at 20 MHz, with the rest of the card
// around it, cycle by cycle: the 74HC574 colour latch (clocked by PC2, fed from port A),
// the 74HC157 picking ink or paper by the pixel bit leaving TXD0, its blanking input (PD6),
// the resistor DAC, and the sync from timer 1's OC1A. It also plays the main computer: it
// sends commands over SPI, a byte at a time, only while BUS_GPIO1 (PD7) is high.
//
//   cardemu FIRMWARE.elf OUTDIR [frames] [tv]
//
// With the card's switch at VGA (or at TV, with "tv"), it writes what the monitor or TV
// would show (OUTDIR/card_start.bmp after start-up, card_commands.bmp after a list of
// commands; vga_ or tv_ in front), the whole frame with its blanking and sync (card_frame.bmp),
// and prints measurements of the timing.
#include "colourcard.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <map>
#include <cmath>


// ---------------------------------------------------------------- the card, with measurements
struct Card : ColourCard {
    std::map<int, long> latch_vs_shift;   // latch edge minus start of the byte's first pixel
    std::map<int, long> unblank_col, blank_col;  // where each line's picture or border starts and ends
    long gap_cycles = 0;                  // unblanked cycles of a picture line with the USART idle
    uint64_t unblank_cyc = 0, last_tx_start = 0;
    std::map<int, long> first_byte_vs_unblank;
    uint64_t latch_cyc = 0; bool latch_pending = false;
    std::map<int, long> compb_entry, ovf_entry, gap_col, t0_entry, capt_entry;
    std::vector<int> late_lines;
    std::map<int, long> frame_lengths;    // lines per frame -> count
    int last_row = 0, first_byte_row = -1;
    std::map<int, long> first_byte_col;    // where each picture line's first pixel byte starts
    bool pic_row(int r) { return vga_now ? r >= 83 && r < 83 + 384 : r >= 66 && r < 66 + 192; }

    void on_latch(Avr &a) override { latch_cyc = a.cyc; latch_pending = true; }
    void on_blank(Avr &a, bool b, int col) override {
        if (row >= 0) (b ? blank_col : unblank_col)[col]++;
        if (!b) unblank_cyc = a.cyc;
    }
    void on_tick(Avr &a, int n) override {
        if (row >= 0) last_row = row;
        if (a.tx_start != last_tx_start && pic_row(row) && row != first_byte_row) {
            first_byte_row = row;
            first_byte_col[col_now(a, (int)(a.cyc - a.tx_start) - 1)]++;   // its first bit is on TXD0 the cycle after
        }
        if (a.tx_start != last_tx_start) {
            if (a.tx_start - unblank_cyc < 30 && pic_row(row)) first_byte_vs_unblank[(int)((long)a.tx_start - (long)unblank_cyc)]++;
            last_tx_start = a.tx_start;
        }
        if (latch_pending && a.tx_start + 64 > latch_cyc) {   // compare with the byte that started nearest
            long dlt = (long)latch_cyc - (long)a.tx_start;
            const long cell = vga_now ? 16 : 32;
            while (dlt > cell / 2) dlt -= cell;
            while (dlt < -cell / 2) dlt += cell;
            if (!blank && row >= 0) { latch_vs_shift[(int)dlt]++; }
            latch_pending = false;
        }
        if (pic_row(row))
            for (int i = 0; i < n; i++) {
                int col = col_now(a, n - 1 - i);
                if (!blank && a.tx_bits == 0 && !a.tx_full) { gap_cycles++; gap_col[col]++; }
            }
        if (row >= 0 && a.pc == 14 * 2) { int c = col_now(a, 0); compb_entry[c]++; if (c > 150 && late_lines.size() < 12) late_lines.push_back(row); }
        if (row >= 0 && a.pc == 12 * 2) { int c = col_now(a, 0); capt_entry[c]++; if (c > 60 && c < 600 && late_lines.size() < 12) late_lines.push_back(row); }
        if (row >= 0 && a.pc == 15 * 2) ovf_entry[col_now(a, 0)]++;
        if (row >= 0 && a.pc == 17 * 2) t0_entry[col_now(a, 0)]++;
        host(a, n);
    }
    void on_frame() override;

    // ---- the main computer: SPI at 4 MHz (8 card cycles a bit), a byte only while GPIO1 is high
    std::vector<uint8_t> out;
    size_t sent = 0;
    int phase = 0; long wait = 0; uint8_t cur = 0;
    long ready_cycles = 0, total_cycles = 0;
    uint64_t send_started = 0, send_done = 0;
    double send_ms = 0;
    std::vector<std::pair<int, int>> overrun_log;   // (line, cycle) of the first overruns
    std::vector<uint8_t> answers;                   // READ's answers, as they came back
    std::vector<size_t> wait_at;                    // after these bytes (a READ's last), send 0x00 until the answer
    bool polling = false, is_poll = false;
    long polls = 0;
    void host(Avr &a, int n) {
        bool rdy = a.pin_read(3) & 0x80;
        total_cycles += n;
        if (rdy) ready_cycles += n;
        if (sent >= out.size()) { ss_low = false; return; }
        if (!send_started) send_started = a.cyc;
        wait -= n;
        if (wait > 0) return;
        if (phase == 0) {                    // check BUS_GPIO1, then clock a byte out
            if (!rdy) return;
            is_poll = polling;
            ss_low = true; cur = is_poll ? 0 : out[sent]; phase = 1; wait = 40;
            uint8_t back = a.spi_slave_out;  // what the card shifts out meanwhile
            a.spi_slave_out = cur;           // after it, the shift register holds what came in
            a.spi_slave_busy = a.cyc + 40;
            if (polling && (back & 0xFE) == 0xA0) { answers.push_back(back); polling = false; }
        } else {                             // the 8th bit is in
            if ((a.d[Avr::SPSR] & 0x80) && overrun_log.size() < 12) overrun_log.push_back({row, col_now(a, 0)});
            a.spi_slave_byte(cur);
            phase = 0; wait = 20;            // the main computer's own time between bytes
            if (is_poll) { polls++; wait = line_len(); return; }   // an answer goes out only at a line start: one poll a line
            sent++;
            for (size_t w : wait_at) if (w == sent) polling = true;
            if (sent == out.size()) { send_done = a.cyc; send_ms = (send_done - send_started) / 20e3; }
        }
    }
};
static Card K;
static Avr &A = K.cpu;

// ---------------------------------------------------------------- pictures
static void rgb(uint8_t c, uint8_t &r, uint8_t &g, uint8_t &b) { ColourCard::rgb(c, r, g, b); }
static void bmp(const std::string &path, int w, int h, const std::vector<uint8_t> &px) {   // px: RGB rows, top first
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) { fprintf(stderr, "can't write %s\n", path.c_str()); return; }
    int stride = (w * 3 + 3) & ~3, size = 54 + stride * h;
    uint8_t hd[54] = {'B', 'M'};
    auto put32 = [&](int o, uint32_t v) { for (int k = 0; k < 4; k++) hd[o + k] = v >> (8 * k); };
    put32(2, size); put32(10, 54); put32(14, 40); put32(18, w); put32(22, h);
    hd[26] = 1; hd[28] = 24;
    fwrite(hd, 1, 54, f);
    std::vector<uint8_t> rowbuf(stride, 0);
    for (int y = h - 1; y >= 0; y--) {
        for (int x = 0; x < w; x++) { rowbuf[x * 3] = px[(y * w + x) * 3 + 2]; rowbuf[x * 3 + 1] = px[(y * w + x) * 3 + 1]; rowbuf[x * 3 + 2] = px[(y * w + x) * 3]; }
        fwrite(rowbuf.data(), 1, stride, f);
    }
    fclose(f);
}
// What a 4:3 screen shows, 768 x 576 square pixels: on a TV 52 us of each line (cycles
// 200-1240) of lines 24-311, each line twice; on VGA cycles 112-624 of lines 35-514
static void tv_picture(const std::string &path) {
    int w = 768, h = 576;
    const int L = K.line_len(), cols = K.shown_w() * 2;
    std::vector<uint8_t> px(w * h * 3);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int line = K.row0() + y * K.shown_h() / h, col = K.col0() + x * cols / w;
            uint8_t c = K.img[line * L + col];
            uint8_t r = 0, g = 0, b = 0;
            if (!(c & 0x80)) rgb(c & 15, r, g, b);
            uint8_t *p = &px[(y * w + x) * 3]; p[0] = r; p[1] = g; p[2] = b;
        }
    bmp(path, w, h, px);
}
// The whole frame, 2 cycles to a pixel (1 on VGA): blanking dark grey, sync dark red
static void frame_picture(const std::string &path) {
    const int L = K.line_len(), step = K.vga_now ? 1 : 2;
    int w = L / step, h = K.lines();
    std::vector<uint8_t> px(w * h * 3);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t c = K.img[y * L + x * step], r, g, b;
            if (!K.sync[y * L + x * step]) { r = 120; g = 0; b = 0; }
            else if (c & 0x80) { r = g = b = 40; }
            else rgb(c & 15, r, g, b);
            uint8_t *p = &px[(y * w + x) * 3]; p[0] = r; p[1] = g; p[2] = b;
        }
    bmp(path, w, h, px);
}

static std::string outdir, prefix;
static int shot_frame = 3, cmd_frame = 4, last_frame = 12;
static bool commands_sent = false, shot_taken = false;
void Card::on_frame() {
    if (frames) frame_lengths[last_row]++;
    if (frames == shot_frame) { tv_picture(outdir + "/" + prefix + "card_start.bmp"); frame_picture(outdir + "/" + prefix + "card_frame.bmp"); }
    if (frames == cmd_frame && !commands_sent) commands_sent = true;
}

// ---------------------------------------------------------------- the main computer's commands
static void cmd(std::initializer_list<int> b) { for (int v : b) K.out.push_back((uint8_t)v); }
static void w16(int v) { K.out.push_back((uint8_t)v); K.out.push_back((uint8_t)(v >> 8)); }
static void text(int col, int row, const char *s) { cmd({0x17, col, row}); for (; *s; s++) K.out.push_back(*s); }
static void line(int x0, int y0, int x1, int y1) { cmd({0x15}); w16(x0); w16(y0); w16(x1); w16(y1); }
static void demo_commands() {
    cmd({0x12, 0});                 // BORDER black
    cmd({0x10, 7, 0x11, 0, 0x0C});  // INK light grey, PAPER black, clear
    cmd({0x10, 14, 0x11, 4}); text(0, 0, " PRINT FROM THE MAIN COMPUTER  ");
    cmd({0x11, 0});
    const int inks[] = {9, 10, 11, 12, 13, 14, 15};
    for (int i = 0; i < 7; i++) { cmd({0x10, inks[i]}); text(2, 2 + i, "SENT OVER THE SYSTEM BUS"); }
    for (int i = 0; i < 64; i++) {  // a fan of lines in changing colours, running off the bottom
        cmd({0x10, 9 + i % 7});
        line(128, 200, i * 4, 80);
    }
    cmd({0x10, 15}); cmd({0x16}); w16(128); w16(132); w16(50);
    cmd({0x18, 26, 18, 6, 6, 0x60});   // a dark yellow block
    cmd({0x10, 10, 0x11, 6}); text(26, 20, "FILL");
    // READ a pixel just set, and the one beside it, then send 0x00 until both answers are back
    cmd({0x10, 15, 0x11, 0, 0x13, 1, 0x14}); w16(3); w16(10);
    cmd({0x1D}); w16(3); w16(10); K.wait_at.push_back(K.out.size());
    cmd({0x1D}); w16(4); w16(10); K.wait_at.push_back(K.out.size());
    // a sprite: a ring, drawn in light cyan
    cmd({0x10, 11, 0x1E}); w16(240); w16(8); cmd({1, 0x3C, 0x42, 0x81, 0x81, 0x81, 0x81, 0x42, 0x3C});
}

static void histogram(const char *what, const std::map<int, long> &m) {
    printf("%s:", what);
    if (m.empty()) printf(" none");
    for (auto &e : m) printf(" %d (x%ld)", e.first, e.second);
    printf("\n");
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: cardemu FIRMWARE.elf OUTDIR [frames] [tv]\n"); return 2; }
    outdir = argv[2];
    if (argc > 3) last_frame = atoi(argv[3]);
    K.vga = !(argc > 4 && std::string(argv[4]) == "tv");
    prefix = K.vga ? "vga_" : "tv_";
    if (K.vga) last_frame = last_frame * 6 / 5;   // the same time: 60 frames a second
    std::string err = K.load_elf(argv[1]);
    if (!err.empty()) { fprintf(stderr, "%s\n", err.c_str()); return 1; }
    demo_commands();
    std::vector<uint8_t> pending; pending.swap(K.out);
    const double F = 20e6;
    while ((K.frames < last_frame || !shot_taken) && A.cyc < (uint64_t)(F * 3)) {
        A.step();
        if (commands_sent && !pending.empty()) { K.out.swap(pending); pending.clear(); }
        if (K.send_done && K.frames > 0 && A.cyc > K.send_done + (uint64_t)(F * 0.25)) {   // 12 frames later
            tv_picture(outdir + "/" + prefix + "card_commands.bmp");
            K.send_done = 0; shot_taken = true;
        }
    }
    printf("%s: emulated %.3f s, %ld frames\n", K.vga ? "VGA" : "TV", A.cyc / F, K.frames);
    std::map<int, long> fl = K.frame_lengths;  // the first, partial frame is not counted
    printf("lines per frame:"); for (auto &e : fl) printf(" %d (x%ld)", e.first, e.second); printf("\n");
    histogram("colour latch minus first pixel, cycles", K.latch_vs_shift);
    histogram("picture or border starts at cycle", K.unblank_col);
    histogram("blanked again at cycle", K.blank_col);
    histogram("line interrupt (compare B) entered at cycle", K.compb_entry);
    histogram("VGA line interrupt (capture, at TOP) entered at cycle", K.capt_entry);
    histogram("line start interrupt entered at cycle", K.ovf_entry);
    histogram("ready-drop interrupt (timer 0) entered at cycle", K.t0_entry);
    printf("late lines:"); for (int l : K.late_lines) printf(" %d", l); printf("\n");
    histogram("idle pixel clock at cycle", K.gap_col);
    histogram("a line's first byte starts shifting, cycles after the unblank", K.first_byte_vs_unblank);
    histogram("a picture line's first pixel leaves at cycle", K.first_byte_col);
    printf("cycles a picture line showed with no pixels shifting: %ld\n", K.gap_cycles);
    printf("SPI: %zu of %zu bytes sent, %u overruns, BUS_GPIO1 ready %.0f%% of the time",
           K.sent, K.out.size(), A.spi_overruns, 100.0 * K.ready_cycles / (K.total_cycles ? K.total_cycles : 1));
    if (K.send_ms > 0) printf(", %.1f ms to send them", K.send_ms);
    printf("\n");
    for (auto &o : K.overrun_log) printf("  overrun at line %d, cycle %d\n", o.first, o.second);
    printf("READ answers:");
    for (uint8_t v : K.answers) printf(" %02X", v);
    printf(" (A1 then A0 expected) after %ld polls, %u SPDR write collisions\n", K.polls, A.spi_wcol);
    return 0;
}
