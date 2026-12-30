// ATmega1284p emulator: the CPU and the parts of the chip the BASIC computer uses.
// With m328 set it is an ATmega328P (the sound chip's): the same peripherals at the same
// addresses, without port A, with 2 KB of RAM and its own interrupt vector numbers.
//
// Every instruction is counted in clock cycles, so timers, interrupts and
// TVout's screen drawing take exactly as long as on the real chip.
// Emulated: the AVR instruction set, ports A-D, timers 0-2, USART0 (receive,
// as the PS/2 keyboard uses it, and transmit in master SPI mode, as the colour
// video card shifts its pixels), SPI (master, and slave for the card), the
// internal EEPROM, the ADC and the interrupts the firmware uses. Board parts (the keyboard, the 25LC640
// memory card, the speaker) are in board.h.
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <cstdio>

struct Avr {
    static constexpr uint32_t F_CPU = 16000000;
    static constexpr int EEPROM_SIZE = 4096;

    uint16_t flash[65536];   // 128 KB, in words
    uint8_t d[65536];        // data space: registers, I/O, RAM (0x100-0x40FF)
    uint8_t eeprom[EEPROM_SIZE];
    bool eeprom_dirty = false;
    uint64_t ee_busy = 0;       // an EEPROM write takes 3.4 ms, during which EEPE stays set

    uint32_t pc = 0;
    uint64_t cyc = 0;
    bool int_inhibit = false;
    long brk = -1, brk2 = -1;
    uint32_t poll_pc = 0xFFFFFFFF;   // a function whose calls are counted (the keyboard check)
    uint32_t track_pc = 0xFFFFFFFF;  // a function followed from its call until it returns (getln)
    uint16_t track_sp = 0;           // its stack pointer on entry; 0 when it isn't running
    uint64_t polls = 0;   // one instruction runs after SEI/RETI before an interrupt

    // Timers
    uint16_t t1cnt = 0;
    uint8_t temp16 = 0;         // shared high-byte register for 16-bit timer access
    uint32_t pre0 = 0, pre1 = 0, pre2 = 0;
    bool oc2a = false;          // Timer 2 compare output, toggled for tones
    // Timer 2's OC2B in fast PWM (the colour card's blanking on VGA): its level, and for each
    // cycle of the last tick
    bool oc2b = false;
    uint8_t oc2b_trace[16];
    bool oc2b_on() { return (d[TCCR2A] >> 4) & 3; }

    // USART0 receive
    std::deque<uint8_t> rx;     // the 2-byte hardware receive FIFO
    bool rx_overrun = false, txc = false;
    void (*serial_out)(uint8_t) = nullptr;

    uint8_t spdr_in = 0xFF;
    uint8_t spi_slave_out = 0xFF;   // slave mode: the byte the chip will send back
    uint64_t spi_master_done = 0;   // master mode: a byte is shifting; SPIF comes at this cycle
    uint64_t spi_slave_busy = 0;    // slave mode: a byte is shifting until this cycle; writing SPDR then collides (WCOL)
    uint32_t spi_wcol = 0;          // slave mode: how many times that happened
    uint32_t spi_overruns = 0;      // slave mode: bytes that came in before the last one was read
    uint16_t last_io_read = 0;      // the last I/O register read (the machine around the chip clears it)

    // TWI (I2C) master, polled: each step (a START, or a byte and its ACK) ends TWI_STEP_BITS
    // SCL periods after it is started, then TWINT and the status in TWSR are set. Its
    // interrupt isn't modelled. The devices on the bus are the board's (Board::twi_*).
    static constexpr int TWI_STEP_BITS = 9;
    bool twi_started = false, twi_pend = false;
    int twi_mode = 0;               // 0 nothing, 1 sending, 2 receiving, 3 next byte is an address
    uint8_t twi_st = 0xF8, twi_rx = 0xFF;
    uint64_t twi_done = 0;

    // Timer 1 compare registers as the counter uses them: in the PWM modes the CPU writes a
    // buffer, copied in at BOTTOM, as on the chip. OC1A's output level (TVout's and the card's sync).
    uint16_t ocr1a_act = 0, ocr1b_act = 0;
    bool oc1a = true;

    // USART0 in master SPI mode (UMSEL0 = 11): a transmit buffer and a shift register,
    // clocked by the baud generator, MSB first. txd_trace holds TXD0 for each cycle of the last tick.
    uint8_t tx_buf = 0, tx_shift = 0, tx_bits = 0;
    bool tx_full = false, txd = true, xck_half = false;
    uint16_t baud_cnt = 0;
    uint64_t tx_start = 0;          // the cycle the last byte began to shift out
    uint8_t txd_trace[16];
    bool mspim() { return (d[UCSR0C] & 0xC0) == 0xC0 && (d[UCSR0B] & 0x08); }

    // Board hooks
    struct Board *board = nullptr;
    bool m328 = false;          // an ATmega328P (set before reset)

    enum : uint16_t {
        PINA = 0x20, DDRA, PORTA, PINB, DDRB, PORTB, PINC, DDRC, PORTC, PIND, DDRD, PORTD,
        TIFR0 = 0x35, TIFR1, TIFR2, PCIFR = 0x3B, EECR = 0x3F, EEDR, EEARL, EEARH, GTCCR = 0x43,
        TCCR0A = 0x44, TCCR0B, TCNT0, OCR0A, OCR0B,
        SPCR = 0x4C, SPSR, SPDR, RAMPZ = 0x5B, SPL = 0x5D, SPH, SREG,
        PCICR = 0x68, PCMSK0 = 0x6B, TIMSK0 = 0x6E, TIMSK1, TIMSK2, ADCL = 0x78, ADCH, ADCSRA, ADMUX = 0x7C,
        TCCR1A = 0x80, TCCR1B, TCNT1L = 0x84, TCNT1H, ICR1L, ICR1H, OCR1AL, OCR1AH, OCR1BL, OCR1BH,
        TCCR2A = 0xB0, TCCR2B, TCNT2, OCR2A, OCR2B,
        TWBR = 0xB8, TWSR, TWAR, TWDR, TWCR,
        UCSR0A = 0xC0, UCSR0B, UCSR0C, UBRR0L = 0xC4, UBRR0H, UDR0,
    };

    Avr() { memset(flash, 0xFF, sizeof flash); memset(eeprom, 0xFF, sizeof eeprom); reset(); }

    void reset() {
        memset(d, 0, 0x100);
        d[SPL] = 0xFF; d[SPH] = m328 ? 0x08 : 0x40;   // RAMEND
        pc = 0; int_inhibit = false;
        t1cnt = 0; pre0 = pre1 = pre2 = 0; oc2a = oc2b = false;
        ocr1a_act = ocr1b_act = 0; oc1a = true;
        tx_full = false; tx_bits = 0; txd = true; baud_cnt = 0; spi_slave_out = 0xFF; spi_master_done = spi_slave_busy = 0;
        rx.clear(); rx_overrun = txc = false;
        d[TWSR] = 0xF8; d[TWDR] = 0xFF; twi_started = twi_pend = false; twi_mode = 0;
    }

    // ---- flags ----
    uint8_t &SR() { return d[SREG]; }
    void flag(int b, bool v) { if (v) d[SREG] |= 1 << b; else d[SREG] &= ~(1 << b); }
    enum { C, Z, N, V, S, H, T, I };

    uint16_t sp() { return d[SPL] | d[SPH] << 8; }
    void set_sp(uint16_t v) { d[SPL] = v; d[SPH] = v >> 8; }
    void push(uint8_t v) { uint16_t s = sp(); wr(s, v); set_sp(s - 1); }
    uint8_t pop() { uint16_t s = sp() + 1; set_sp(s); return rd(s); }
    void push_pc(uint32_t a) { push(a & 0xFF); push((a >> 8) & 0xFF); }
    uint32_t pop_pc() { uint32_t h = pop(); return h << 8 | pop(); }

    uint16_t reg16(int r) { return d[r] | d[r + 1] << 8; }
    void set_reg16(int r, uint16_t v) { d[r] = v; d[r + 1] = v >> 8; }

    // ---- memory ----
    uint8_t rd(uint16_t a) { return (a >= 0x20 && a < 0x100) ? io_rd(a) : d[a]; }
    long watch = -1;   // debugging: report writes to this data address
    void wr(uint16_t a, uint8_t v) {
        if (a == watch) [[unlikely]] fprintf(stderr, "write %02X to %04X at pc %05X (SP %04X)\n", v, a, pc * 2, sp());
        if (a >= 0x20 && a < 0x100) io_wr(a, v); else d[a] = v;
    }
    uint8_t flash_byte(uint32_t a) { uint16_t w = flash[(a >> 1) & 0xFFFF]; return (a & 1) ? w >> 8 : w & 0xFF; }

    uint8_t io_rd(uint16_t a);
    void io_wr(uint16_t a, uint8_t v);
    uint8_t pin_read(int port);
    void port_changed(int port);
    void twi_control(uint8_t v);
    void twi_poll() {
        if (!twi_pend || cyc < twi_done) return;
        twi_pend = false;
        d[TWCR] |= 0x80;
        d[TWSR] = (d[TWSR] & 3) | twi_st;
        if (twi_mode == 2 && (twi_st == 0x50 || twi_st == 0x58)) d[TWDR] = twi_rx;
    }

    // ---- arithmetic with flags ----
    uint8_t add(uint8_t a, uint8_t b, int c) {
        uint8_t r = a + b + c;
        flag(H, ((a & 0xF) + (b & 0xF) + c) > 0xF);
        flag(C, (a + b + c) > 0xFF);
        bool v = (~(a ^ b) & (a ^ r) & 0x80);
        flag(V, v); flag(N, r & 0x80); flag(S, (r >> 7 & 1) ^ v); flag(Z, r == 0);
        return r;
    }
    uint8_t sub(uint8_t a, uint8_t b, int c, bool keepz) {
        uint8_t r = a - b - c;
        flag(H, ((a & 0xF) - (b & 0xF) - c) < 0);
        flag(C, (a - b - c) < 0);
        bool v = ((a ^ b) & (a ^ r) & 0x80);
        flag(V, v); flag(N, r & 0x80); flag(S, (r >> 7 & 1) ^ v);
        flag(Z, keepz ? (r == 0 && (SR() >> Z & 1)) : r == 0);
        return r;
    }
    uint8_t logic(uint8_t r) {
        flag(V, 0); flag(N, r & 0x80); flag(S, r & 0x80); flag(Z, r == 0);
        return r;
    }
    void nzs(uint8_t r) {   // N, Z and S from V already set
        flag(N, r & 0x80); flag(Z, r == 0); flag(S, ((r >> 7) & 1) ^ ((SR() >> V) & 1));
    }

    static bool two_words(uint16_t op) {
        return (op & 0xFC0F) == 0x9000 || (op & 0xFE0C) == 0x940C;   // LDS/STS, JMP/CALL
    }

    // ---- interrupts ----
    int pending_vector();
    void enter_interrupt(int v);

    void tick(int n);
    void step();
    void spi_slave_byte(uint8_t in);
    // An input of port B..D changed from outside (old and new levels): sets the pin change flag
    void pin_change(int port, uint8_t old, uint8_t now) {
        int bank = port - 1;   // PCINT0 is port A on the 1284P, B on the 328P
        if (!m328) bank = port;
        if (bank < 0 || bank > 3) return;
        uint8_t mask = d[bank == 3 ? 0x73 : PCMSK0 + bank];   // PCMSK3 is apart from the others
        if ((old ^ now) & mask) d[PCIFR] |= 1 << bank;
    }
    void run_until(uint64_t target) { while (cyc < target) step(); }
};

// The parts of the board outside the chip.
struct Board {
    virtual uint8_t ext_pins(int port, uint8_t &driven) = 0;   // levels other chips drive on a port
    virtual void pins_changed(Avr &a, int port) = 0;
    virtual uint8_t spi(Avr &a, uint8_t out) = 0;
    virtual void tick(Avr &a, int n) = 0;
    // I2C: the address byte after a START (true if a device answers), a byte written
    // (true for ACK), a byte read (ack: the master will ACK it), and the STOP
    virtual bool twi_addr(Avr &, uint8_t) { return false; }
    virtual bool twi_write(Avr &, uint8_t) { return false; }
    virtual uint8_t twi_read(Avr &, bool) { return 0xFF; }
    virtual void twi_stop(Avr &) {}
    virtual ~Board() {}
};

inline void Avr::twi_control(uint8_t v) {
    bool go = v & 0x80;   // writing 1 to TWINT clears it and starts the next step
    d[TWCR] = (v & 0x7F) | (go ? 0 : (d[TWCR] & 0x80));
    if (!(v & 0x04)) { twi_started = twi_pend = false; twi_mode = 0; return; }   // TWEN off
    if (!go) return;
    uint32_t bit = 16 + 2 * d[TWBR] * (1u << (2 * (d[TWSR] & 3)));
    if (v & 0x10) {   // STOP, then a START if TWSTA is set too
        if (board && twi_started) board->twi_stop(*this);
        twi_started = false; twi_mode = 0;
        d[TWCR] &= ~0x10;
        if (!(v & 0x20)) return;
    }
    uint8_t st;
    if (v & 0x20) { st = twi_started ? 0x10 : 0x08; twi_started = true; twi_mode = 3; }
    else if (twi_mode == 3) {
        uint8_t sla = d[TWDR];
        bool ack = board && board->twi_addr(*this, sla);
        if (sla & 1) { st = ack ? 0x40 : 0x48; twi_mode = ack ? 2 : 0; }
        else { st = ack ? 0x18 : 0x20; twi_mode = ack ? 1 : 0; }
    }
    else if (twi_mode == 1) st = board && board->twi_write(*this, d[TWDR]) ? 0x28 : 0x30;
    else if (twi_mode == 2) {
        bool ack = v & 0x40;
        twi_rx = board ? board->twi_read(*this, ack) : 0xFF;
        st = ack ? 0x50 : 0x58;
    }
    else return;   // nothing to do: TWINT stays clear, as on a bus with no START
    twi_st = st;
    twi_done = cyc + (uint64_t)TWI_STEP_BITS * bit;
    twi_pend = true;
}

inline uint8_t Avr::pin_read(int port) {
    uint8_t ddr = d[DDRA + 3 * port], prt = d[PORTA + 3 * port];
    uint8_t driven = 0, ext = board ? board->ext_pins(port, driven) : 0;
    // Inputs: what another chip drives, else the pull-up if it is on, else 0.
    uint8_t in = (ext & driven) | (prt & ~driven);
    return (prt & ddr) | (in & ~ddr);
}

inline void Avr::port_changed(int port) { if (board) board->pins_changed(*this, port); }

inline uint8_t Avr::io_rd(uint16_t a) {
    last_io_read = a;
    switch (a) {
    case PINA: return pin_read(0);
    case PINB: return pin_read(1);
    case PINC: return pin_read(2);
    case PIND: return pin_read(3);
    case EECR: return d[EECR] | (cyc < ee_busy ? 0x02 : 0);
    case TCNT1L: temp16 = t1cnt >> 8; return t1cnt & 0xFF;
    case ICR1L: temp16 = d[ICR1H]; return d[ICR1L];
    case TCNT1H: case ICR1H: return temp16;
    case SPDR: d[SPSR] &= 0x3F; return spdr_in;   // clears SPIF and WCOL
    case TWCR: case TWSR: case TWDR: twi_poll(); return d[a];
    case UCSR0A: return (rx.empty() ? 0 : 0x80) | (txc ? 0x40 : 0) | ((mspim() && tx_full) ? 0 : 0x20) | (rx_overrun ? 0x08 : 0) | (d[a] & 0x03);
    case UDR0: {
        if (rx.empty()) return 0;
        uint8_t v = rx.front(); rx.pop_front(); rx_overrun = false;
        return v;
    }
    default: return d[a];
    }
}

inline void Avr::io_wr(uint16_t a, uint8_t v) {
    switch (a) {
    case PINA: case PINB: case PINC: case PIND:   // writing 1 to PINx toggles PORTx
        d[a + 2] ^= v; port_changed((a - PINA) / 3); return;
    case DDRA: case PORTA: case DDRB: case PORTB: case DDRC: case PORTC: case DDRD: case PORTD:
        d[a] = v; port_changed((a - PINA) / 3); return;
    case TIFR0: case TIFR1: case TIFR2: case PCIFR: d[a] &= ~v; return;
    case GTCCR:   // TSM holds timers 0-2 (their prescalers reset) until it is cleared, so they start together
        if (v & 1) pre0 = pre1 = 0;
        if (v & 2) pre2 = 0;
        d[a] = v & 0x80 ? v : 0;
        return;
    case TWCR: twi_poll(); twi_control(v); return;
    case TWSR: d[a] = (d[a] & 0xF8) | (v & 3); return;   // only the prescaler can be written
    case EECR: {
        uint16_t ea = (d[EEARL] | d[EEARH] << 8) % EEPROM_SIZE;
        bool armed = d[EECR] & 0x04;
        d[EECR] = v & 0x3C;   // EEPM1:0, EERIE, EEMPE kept; EERE and EEPE finish at once
        if (v & 0x01) d[EEDR] = eeprom[ea];
        if ((v & 0x02) && (armed || (v & 0x04)) && cyc >= ee_busy) {
            switch ((v >> 4) & 3) {
            case 0: eeprom[ea] = d[EEDR]; break;
            case 1: eeprom[ea] = 0xFF; break;
            case 2: eeprom[ea] &= d[EEDR]; break;
            }
            eeprom_dirty = true;
            ee_busy = cyc + F_CPU / 10000 * 34;
            d[EECR] &= ~0x04;
        }
        return;
    }
    case SPDR:
        if (!(d[SPCR] & 0x10)) {   // slave: sent when the master clocks, unless it is clocking now
            if (cyc < spi_slave_busy) { d[SPSR] |= 0x40; spi_wcol++; } else spi_slave_out = v;
            return;
        }
        spdr_in = board ? board->spi(*this, v) : 0xFF;
        {   // 8 SPI clocks: SCK is the CPU clock / 4, 16, 64 or 128, twice as fast with SPI2X
            static const int div[4] = {4, 16, 64, 128};
            spi_master_done = cyc + 8 * div[d[SPCR] & 3] / ((d[SPSR] & 1) ? 2 : 1);
        }
        return;
    case ADCSRA:
        d[a] = (v & ~0x10) | ((v & 0x10) ? 0 : (d[a] & 0x10));   // writing 1 clears ADIF
        if (v & 0x40) {   // start a conversion: a quiet, floating input
            static uint32_t noise = 12345;
            noise = noise * 1103515245u + 12345u;
            uint16_t r = 500 + ((noise >> 16) % 24);
            d[ADCL] = r & 0xFF; d[ADCH] = r >> 8;
            d[a] = (d[a] & ~0x40) | 0x10;
        }
        return;
    case TCCR0B: case TCCR1B: {   // a new clock: what is left of the prescaler is under one tick
        static const uint16_t dv01[8] = {0, 1, 8, 64, 256, 1024, 0, 0};
        uint32_t &pre = a == TCCR0B ? pre0 : pre1;
        if (uint16_t dv = dv01[v & 7]) pre %= dv; else pre = 0;
        d[a] = v;
        return;
    }
    case TCNT1L: t1cnt = temp16 << 8 | v; return;
    case ICR1L: d[a] = v; d[a + 1] = temp16; return;
    case OCR1AL: case OCR1BL: {
        d[a] = v; d[a + 1] = temp16;
        int wgm = (d[TCCR1A] & 3) | ((d[TCCR1B] >> 1) & 0x0C);
        bool buffered = wgm == 5 || wgm == 6 || wgm == 7 || wgm == 14 || wgm == 15;   // fast PWM (phase correct isn't used)
        if (!buffered) (a == OCR1AL ? ocr1a_act : ocr1b_act) = v | temp16 << 8;
        return;
    }
    case UBRR0L: d[a] = v; baud_cnt = (d[UBRR0H] << 8 | v) & 0xFFF; return;   // restarts the baud generator
    case TCNT1H: case ICR1H: case OCR1AH: case OCR1BH: temp16 = v; return;
    case UCSR0A:
        if (v & 0x40) txc = false;
        d[a] = v & 0x03;
        return;
    case UCSR0B:
        d[a] = v;
        if (!(v & 0x10)) rx.clear();
        return;
    case SREG:   // like SEI, setting I lets one more instruction run first (gcc relies on this)
        if ((v & 0x80) && !(d[SREG] & 0x80)) int_inhibit = true;
        d[a] = v;
        return;
    case UDR0:
        if (mspim()) { if (!tx_full) { tx_buf = v; tx_full = true; } return; }
        if (d[UCSR0B] & 0x08) { if (serial_out) serial_out(v); txc = true; }
        return;
    default: d[a] = v;
    }
}

inline int Avr::pending_vector() {
    uint8_t f;
    if ((f = d[PCIFR] & d[PCICR] & 0x0F)) return f & 1 ? 4 : f & 2 ? 5 : f & 4 ? 6 : 7;   // PCINT0-3
    if ((f = d[TIFR2] & d[TIMSK2] & 7)) return f & 2 ? 9 : f & 4 ? 10 : 11;
    if ((f = d[TIFR1] & d[TIMSK1] & 0x27)) return f & 0x20 ? 12 : f & 2 ? 13 : f & 4 ? 14 : 15;
    if ((f = d[TIFR0] & d[TIMSK0] & 7)) return f & 2 ? 16 : f & 4 ? 17 : 18;
    if ((d[SPCR] & 0x80) && (d[SPSR] & 0x80)) return 19;
    uint8_t b = d[UCSR0B];
    if ((b & 0x80) && !rx.empty()) return 20;
    if ((b & 0x20) && !(mspim() && tx_full)) return 21;   // UDRE: outside SPI mode the buffer is always empty
    if ((b & 0x40) && txc) return 22;
    if ((d[ADCSRA] & 0x18) == 0x18) return 24;
    if (d[EECR] & 0x08) return 25;    // EEPROM ready
    return 0;
}

inline void Avr::enter_interrupt(int v) {
    switch (v) {   // flags that the hardware clears when it runs the handler
    case 4: case 5: case 6: case 7: d[PCIFR] &= ~(1 << (v - 4)); break;
    case 9: d[TIFR2] &= ~2; break; case 10: d[TIFR2] &= ~4; break; case 11: d[TIFR2] &= ~1; break;
    case 12: d[TIFR1] &= ~0x20; break; case 13: d[TIFR1] &= ~2; break;
    case 14: d[TIFR1] &= ~4; break; case 15: d[TIFR1] &= ~1; break;
    case 16: d[TIFR0] &= ~2; break; case 17: d[TIFR0] &= ~4; break; case 18: d[TIFR0] &= ~1; break;
    case 19: d[SPSR] &= 0x7F; break;
    case 22: txc = false; break;
    case 24: d[ADCSRA] &= ~0x10; break;
    }
    push_pc(pc);
    flag(I, 0);
    // The vectors here are the 1284P's. The 328P has no INT2 or PCINT3, so its vectors from
    // the timers on are 2 earlier (its pin changes 1); its ADC and EEPROM come before the
    // analog comparator.
    if (m328) v = v == 24 ? 21 : v == 25 ? 22 : v >= 9 ? v - 2 : v >= 4 ? v - 1 : v;
    pc = v * 2;
    cyc += 5;
    tick(5);
}

inline void Avr::tick(int n) {
    static const uint16_t div01[8] = {0, 1, 8, 64, 256, 1024, 0, 0};
    static const uint16_t div2[8] = {0, 1, 8, 32, 64, 128, 256, 1024};

    const bool halted = d[GTCCR] & 0x80;
    if (halted) pre0 = pre1 = pre2 = 0;
    // Timer 0 (millis)
    if (uint16_t dv = halted ? 0 : div01[d[TCCR0B] & 7]) {
        pre0 += n;
        while (pre0 >= dv) {
            pre0 -= dv;
            int wgm = (d[TCCR0A] & 3) | ((d[TCCR0B] >> 1) & 4);
            uint8_t top = (wgm == 2 || wgm == 7) ? d[OCR0A] : 0xFF;
            uint8_t &t = d[TCNT0];
            if (t == top) { t = 0; if (wgm != 2 || top == 0xFF) d[TIFR0] |= 1; }
            else t++;
            if (t == d[OCR0A]) d[TIFR0] |= 2;
            if (t == d[OCR0B]) d[TIFR0] |= 4;
        }
    }
    // Timer 1 (TVout's scan lines)
    if (uint16_t dv = halted ? 0 : div01[d[TCCR1B] & 7]) {
        pre1 += n;
        while (pre1 >= dv) {
            pre1 -= dv;
            int wgm = (d[TCCR1A] & 3) | ((d[TCCR1B] >> 1) & 0x0C);
            uint16_t icr = d[ICR1L] | d[ICR1H] << 8, ocra = ocr1a_act;
            uint16_t top;
            switch (wgm) {
            case 4: case 15: case 9: case 11: top = ocra; break;
            case 12: case 14: case 8: case 10: top = icr; break;
            case 1: case 5: top = 0xFF; break;
            case 2: case 6: top = 0x1FF; break;
            case 3: case 7: top = 0x3FF; break;
            default: top = 0xFFFF;
            }
            int com = d[TCCR1A] >> 6;
            bool fast = wgm == 5 || wgm == 6 || wgm == 7 || wgm == 14 || wgm == 15;
            if (t1cnt == top) {
                t1cnt = 0;
                if ((wgm != 4 && wgm != 12) || top == 0xFFFF) d[TIFR1] |= 1;
                if (wgm == 12 || wgm == 14) d[TIFR1] |= 0x20;   // ICF1: set at TOP when ICR1 is TOP
                if (fast) {   // BOTTOM: the compare buffers are copied in, OC1A starts its pulse
                    ocr1a_act = d[OCR1AL] | d[OCR1AH] << 8; ocr1b_act = d[OCR1BL] | d[OCR1BH] << 8;
                    ocra = (wgm == 15) ? top : ocr1a_act;
                    if (com == 2) oc1a = true; else if (com == 3) oc1a = false;
                }
            } else t1cnt++;
            if (t1cnt == ocra) {
                d[TIFR1] |= 2;
                if (fast) { if (com == 2) oc1a = false; else if (com == 3) oc1a = true; }
            }
            if (t1cnt == ocr1b_act) d[TIFR1] |= 4;
        }
    }
    // Timer 2 (tones; the colour card's blanking), a cycle at a time for OC2B's trace
    if (uint16_t dv = halted ? 0 : div2[d[TCCR2B] & 7]) {
        int wgm = (d[TCCR2A] & 3) | ((d[TCCR2B] >> 1) & 4);
        uint8_t top = (wgm == 2 || wgm == 7) ? d[OCR2A] : 0xFF;
        bool fast = wgm == 3 || wgm == 7;
        int comb = (d[TCCR2A] >> 4) & 3;
        for (int i = 0; i < n; i++) {
            if (++pre2 >= dv) {
                pre2 = 0;
                uint8_t &t = d[TCNT2];
                if (t == top) {
                    t = 0; if (wgm != 2 || top == 0xFF) d[TIFR2] |= 1;
                    if (fast) { if (comb == 2) oc2b = true; else if (comb == 3) oc2b = false; }   // BOTTOM
                }
                else t++;
                if (t == d[OCR2A]) {
                    d[TIFR2] |= 2;
                    if (((d[TCCR2A] >> 6) & 3) == 1) oc2a = !oc2a;
                }
                if (t == d[OCR2B]) {
                    d[TIFR2] |= 4;
                    if (fast) { if (comb == 2) oc2b = false; else if (comb == 3) oc2b = true; }
                }
            }
            if (i < 16) oc2b_trace[i] = oc2b;
        }
    } else for (int i = 0; i < n && i < 16; i++) oc2b_trace[i] = oc2b;
    // USART0 in master SPI mode: a bit lasts 2 (UBRR + 1) cycles
    if (mspim()) {
        uint16_t ubrr = (d[UBRR0H] << 8 | d[UBRR0L]) & 0xFFF;
        for (int i = 0; i < n; i++) {
            if (baud_cnt == 0) {
                baud_cnt = ubrr;
                xck_half = !xck_half;
                if (!xck_half) {   // a bit boundary
                    if (tx_bits) { tx_bits--; tx_shift <<= 1; if (!tx_bits && !tx_full) txc = true; }
                    if (!tx_bits && tx_full) { tx_shift = tx_buf; tx_bits = 8; tx_full = false; tx_start = cyc - n + i; }
                    txd = tx_bits ? tx_shift >> 7 : 1;
                }
            } else baud_cnt--;
            if (i < 16) txd_trace[i] = txd;
        }
    }
    if (spi_master_done && cyc >= spi_master_done) { spi_master_done = 0; d[SPSR] |= 0x80; }
    if (board) board->tick(*this, n);
}

// SPI slave: a master has clocked in a byte (call it when its 8th bit is in)
inline void Avr::spi_slave_byte(uint8_t in) {
    if (d[SPSR] & 0x80) spi_overruns++;
    spdr_in = in;
    d[SPSR] |= 0x80;
}

inline void Avr::step() {
    bool inh = int_inhibit;
    int_inhibit = false;
    if (!inh && (d[SREG] & 0x80)) {
        if (int v = pending_vector()) { enter_interrupt(v); return; }
    }

    if (brk >= 0 && (pc * 2 == brk || pc * 2 == brk2)) fprintf(stderr, "%.4f at %05X: r18=%02X r20=%02X r22=%04X r24=%04X SP=%04X\n", cyc / 16e6, pc * 2, d[18], d[20], reg16(22), reg16(24), sp());
    if (pc == poll_pc) polls++;
    if (pc == track_pc) track_sp = sp();
    uint16_t op = flash[pc & 0xFFFF];
    uint32_t npc = pc + 1;
    int c = 1;
    int rd5 = (op >> 4) & 0x1F, rr5 = (op & 0xF) | ((op >> 5) & 0x10);
    int rdh = 16 + ((op >> 4) & 0xF);
    uint8_t k8 = (op & 0xF) | ((op >> 4) & 0xF0);
    auto skip = [&]() { int len = two_words(flash[npc & 0xFFFF]) ? 2 : 1; npc += len; c += len; };

    switch (op >> 12) {
    case 0x0:
        switch ((op >> 10) & 3) {
        case 0:
            switch ((op >> 8) & 3) {
            case 1: { int a = ((op >> 4) & 0xF) * 2, b = (op & 0xF) * 2; d[a] = d[b]; d[a + 1] = d[b + 1]; break; }   // MOVW
            case 2: {   // MULS
                int a = 16 + ((op >> 4) & 0xF), b = 16 + (op & 0xF);
                uint16_t r = (int16_t)((int8_t)d[a] * (int8_t)d[b]);
                d[0] = r; d[1] = r >> 8; flag(C, r >> 15); flag(Z, r == 0); c = 2; break;
            }
            case 3: {   // MULSU, FMUL, FMULS, FMULSU
                int a = 16 + ((op >> 4) & 7), b = 16 + (op & 7), t = ((op >> 6) & 2) | ((op >> 3) & 1);
                int32_t r;
                if (t == 0) r = (int8_t)d[a] * (uint8_t)d[b];
                else if (t == 1) r = (uint8_t)d[a] * (uint8_t)d[b];
                else if (t == 2) r = (int8_t)d[a] * (int8_t)d[b];
                else r = (int8_t)d[a] * (uint8_t)d[b];
                uint16_t u = (uint16_t)r;
                bool cf = u >> 15;
                if (t) u <<= 1;
                d[0] = u; d[1] = u >> 8; flag(C, cf); flag(Z, u == 0); c = 2; break;
            }
            default: break;   // NOP
            }
            break;
        case 1: sub(d[rd5], d[rr5], SR() & 1, true); break;           // CPC
        case 2: d[rd5] = sub(d[rd5], d[rr5], SR() & 1, true); break;  // SBC
        case 3: d[rd5] = add(d[rd5], d[rr5], 0); break;               // ADD
        }
        break;
    case 0x1:
        switch ((op >> 10) & 3) {
        case 0: if (d[rd5] == d[rr5]) skip(); break;                  // CPSE
        case 1: sub(d[rd5], d[rr5], 0, false); break;                 // CP
        case 2: d[rd5] = sub(d[rd5], d[rr5], 0, false); break;        // SUB
        case 3: d[rd5] = add(d[rd5], d[rr5], SR() & 1); break;        // ADC
        }
        break;
    case 0x2:
        switch ((op >> 10) & 3) {
        case 0: d[rd5] = logic(d[rd5] & d[rr5]); break;
        case 1: d[rd5] = logic(d[rd5] ^ d[rr5]); break;
        case 2: d[rd5] = logic(d[rd5] | d[rr5]); break;
        case 3: d[rd5] = d[rr5]; break;
        }
        break;
    case 0x3: sub(d[rdh], k8, 0, false); break;                       // CPI
    case 0x4: d[rdh] = sub(d[rdh], k8, SR() & 1, true); break;        // SBCI
    case 0x5: d[rdh] = sub(d[rdh], k8, 0, false); break;              // SUBI
    case 0x6: d[rdh] = logic(d[rdh] | k8); break;                     // ORI
    case 0x7: d[rdh] = logic(d[rdh] & k8); break;                     // ANDI
    case 0x8: case 0xA: {                                             // LDD/STD with displacement
        int q = (op & 7) | ((op >> 7) & 0x18) | ((op >> 8) & 0x20);
        uint16_t addr = reg16(op & 8 ? 28 : 30) + q;
        if (op & 0x200) wr(addr, d[rd5]); else d[rd5] = rd(addr);
        c = 2;
        break;
    }
    case 0x9:
        switch ((op >> 9) & 7) {
        case 0: {   // loads
            int m = op & 0xF;
            c = 2;
            switch (m) {
            case 0x0: d[rd5] = rd(flash[npc & 0xFFFF]); npc++; break;
            case 0x1: { uint16_t z = reg16(30); d[rd5] = rd(z); set_reg16(30, z + 1); break; }
            case 0x2: { uint16_t z = reg16(30) - 1; set_reg16(30, z); d[rd5] = rd(z); c = 3; break; }
            case 0x4: d[rd5] = flash_byte(reg16(30)); c = 3; break;
            case 0x5: { uint16_t z = reg16(30); d[rd5] = flash_byte(z); set_reg16(30, z + 1); c = 3; break; }
            case 0x6: d[rd5] = flash_byte((uint32_t)d[RAMPZ] << 16 | reg16(30)); c = 3; break;
            case 0x7: {
                uint32_t z = (uint32_t)d[RAMPZ] << 16 | reg16(30);
                d[rd5] = flash_byte(z); z++;
                set_reg16(30, z); d[RAMPZ] = z >> 16; c = 3; break;
            }
            case 0x9: { uint16_t y = reg16(28); d[rd5] = rd(y); set_reg16(28, y + 1); break; }
            case 0xA: { uint16_t y = reg16(28) - 1; set_reg16(28, y); d[rd5] = rd(y); c = 3; break; }
            case 0xC: d[rd5] = rd(reg16(26)); break;
            case 0xD: { uint16_t x = reg16(26); d[rd5] = rd(x); set_reg16(26, x + 1); break; }
            case 0xE: { uint16_t x = reg16(26) - 1; set_reg16(26, x); d[rd5] = rd(x); c = 3; break; }
            case 0xF: d[rd5] = pop(); break;
            default: c = 1;
            }
            break;
        }
        case 1: {   // stores
            int m = op & 0xF;
            uint8_t v = d[rd5];
            c = 2;
            switch (m) {
            case 0x0: wr(flash[npc & 0xFFFF], v); npc++; break;
            case 0x1: { uint16_t z = reg16(30); wr(z, v); set_reg16(30, z + 1); break; }
            case 0x2: { uint16_t z = reg16(30) - 1; set_reg16(30, z); wr(z, v); break; }
            case 0x9: { uint16_t y = reg16(28); wr(y, v); set_reg16(28, y + 1); break; }
            case 0xA: { uint16_t y = reg16(28) - 1; set_reg16(28, y); wr(y, v); break; }
            case 0xC: wr(reg16(26), v); break;
            case 0xD: { uint16_t x = reg16(26); wr(x, v); set_reg16(26, x + 1); break; }
            case 0xE: { uint16_t x = reg16(26) - 1; set_reg16(26, x); wr(x, v); break; }
            case 0xF: push(v); break;
            default: c = 1;
            }
            break;
        }
        case 2: {   // one-operand instructions and the rest
            int m = op & 0xF;
            uint8_t &r = d[rd5];
            switch (m) {
            case 0x0: r = ~r; flag(C, 1); logic(r); break;                                   // COM
            case 0x1: {                                                                       // NEG
                uint8_t a = r; r = 0 - a;
                flag(H, (r | a) & 8); flag(V, r == 0x80); flag(C, r != 0);
                flag(N, r & 0x80); flag(Z, r == 0); flag(S, ((r >> 7) & 1) ^ (r == 0x80));
                break;
            }
            case 0x2: r = (r << 4) | (r >> 4); break;                                         // SWAP
            case 0x3: r++; flag(V, r == 0x80); nzs(r); break;                                 // INC
            case 0x5: flag(C, r & 1); r = (r >> 1) | (r & 0x80);                              // ASR
                flag(N, r & 0x80); flag(V, ((r >> 7) & 1) ^ (SR() & 1)); flag(Z, r == 0);
                flag(S, ((SR() >> N) ^ (SR() >> V)) & 1); break;
            case 0x6: flag(C, r & 1); r >>= 1; flag(N, 0); flag(V, SR() & 1); flag(Z, r == 0); // LSR
                flag(S, SR() & 1); break;
            case 0x7: {                                                                       // ROR
                int cin = SR() & 1; flag(C, r & 1); r = (r >> 1) | (cin << 7);
                flag(N, r & 0x80); flag(V, ((r >> 7) & 1) ^ (SR() & 1)); flag(Z, r == 0);
                flag(S, ((SR() >> N) ^ (SR() >> V)) & 1); break;
            }
            case 0xA: r--; flag(V, r == 0x7F); nzs(r); break;                                 // DEC
            case 0xC: case 0xD:                                                               // JMP
                npc = ((uint32_t)(((op >> 3) & 0x3E) | (op & 1)) << 16) | flash[npc & 0xFFFF];
                c = 3; break;
            case 0xE: case 0xF:                                                               // CALL
                push_pc(npc + 1);
                npc = ((uint32_t)(((op >> 3) & 0x3E) | (op & 1)) << 16) | flash[npc & 0xFFFF];
                c = 4; break;
            case 0x8:
                if (op & 0x100) {
                    switch (op) {
                    case 0x9508:                                                              // RET
                        npc = pop_pc(); c = 4;
                        if (track_sp && sp() > track_sp) track_sp = 0;   // the tracked function returned
                        break;
                    case 0x9518: npc = pop_pc(); flag(I, 1); int_inhibit = true; c = 4; break; // RETI
                    case 0x95C8: d[0] = flash_byte(reg16(30)); c = 3; break;                  // LPM
                    case 0x95D8: d[0] = flash_byte((uint32_t)d[RAMPZ] << 16 | reg16(30)); c = 3; break; // ELPM
                    default: break;   // SLEEP, BREAK, WDR, SPM
                    }
                } else {
                    int s = (op >> 4) & 7;
                    if (op & 0x80) flag(s, 0);
                    else { if (s == I && !(SR() & 0x80)) int_inhibit = true; flag(s, 1); }
                }
                break;
            case 0x9:
                if (op == 0x9409) { npc = reg16(30); c = 2; }                                  // IJMP
                else if (op == 0x9509) { push_pc(npc); npc = reg16(30); c = 3; }               // ICALL
                break;
            default: break;
            }
            break;
        }
        case 3: {   // ADIW / SBIW
            int rp = 24 + ((op >> 4) & 3) * 2;
            uint16_t k = (op & 0xF) | ((op >> 2) & 0x30), a = reg16(rp), r;
            if (!(op & 0x100)) {
                r = a + k;
                flag(V, !(a & 0x8000) && (r & 0x8000)); flag(C, !(r & 0x8000) && (a & 0x8000));
            } else {
                r = a - k;
                flag(V, (a & 0x8000) && !(r & 0x8000)); flag(C, (r & 0x8000) && !(a & 0x8000));
            }
            set_reg16(rp, r);
            flag(N, r & 0x8000); flag(Z, r == 0); flag(S, ((SR() >> N) ^ (SR() >> V)) & 1);
            c = 2;
            break;
        }
        case 4: case 5: {   // CBI, SBIC, SBI, SBIS
            uint16_t a = 0x20 + ((op >> 3) & 0x1F);
            uint8_t bit = 1 << (op & 7);
            switch ((op >> 8) & 3) {
            case 0: wr(a, rd(a) & ~bit); c = 2; break;
            case 1: if (!(rd(a) & bit)) skip(); break;
            case 2: wr(a, rd(a) | bit); c = 2; break;
            case 3: if (rd(a) & bit) skip(); break;
            }
            break;
        }
        default: {   // MUL
            uint16_t r = d[rd5] * d[rr5];
            d[0] = r; d[1] = r >> 8; flag(C, r >> 15); flag(Z, r == 0); c = 2;
            break;
        }
        }
        break;
    case 0xB: {   // IN / OUT
        uint16_t a = 0x20 + ((op & 0xF) | ((op >> 5) & 0x30));
        if (op & 0x800) wr(a, d[rd5]); else d[rd5] = rd(a);
        break;
    }
    case 0xC: npc = pc + 1 + ((int16_t)(op << 4) >> 4); c = 2; break;                    // RJMP
    case 0xD: push_pc(npc); npc = pc + 1 + ((int16_t)(op << 4) >> 4); c = 3; break;       // RCALL
    case 0xE: d[rdh] = k8; break;                                                         // LDI
    case 0xF:
        if (!(op & 0x800)) {   // BRBS / BRBC
            bool set = (SR() >> (op & 7)) & 1;
            if (set != bool(op & 0x400)) { npc = pc + 1 + ((int8_t)(op >> 2 & 0xFE) >> 1); c = 2; }
        } else {
            int b = op & 7;
            switch ((op >> 9) & 3) {
            case 0: if (SR() & 0x40) d[rd5] |= 1 << b; else d[rd5] &= ~(1 << b); break;   // BLD
            case 1: flag(T, (d[rd5] >> b) & 1); break;                                     // BST
            case 2: if (!((d[rd5] >> b) & 1)) skip(); break;                               // SBRC
            case 3: if ((d[rd5] >> b) & 1) skip(); break;                                  // SBRS
            }
        }
        break;
    }
    pc = npc & 0xFFFF;
    cyc += c;
    tick(c);
}
