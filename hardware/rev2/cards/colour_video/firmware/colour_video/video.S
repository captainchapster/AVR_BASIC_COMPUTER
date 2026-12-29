; Colour video card: the scan line interrupt. Timer 1 runs one PAL line in 1280 cycles
; (64 us at 20 MHz); its compare B interrupt comes shortly after each line's sync pulse.
;
; A picture line is 32 cells of 8 pixels, 32 cycles each. USART0 (master SPI mode, 5 MHz)
; shifts a cell's pixel byte out of TXD0 while the next one waits in its buffer, so the
; pixels run on without a gap. At the moment each cell's first pixel leaves the USART, a
; pulse on PC2 clocks the cell's colour byte (already on port A) into the 74HC574, and the
; 74HC157 then shows ink for 1 bits and paper for 0 bits. Every instruction below is
; counted: a cell is exactly 32 cycles, and the interrupt's entry jitter (up to 31 cycles)
; is taken out by reading the timer and jumping part way into a run of NOPs.

#include <avr/io.h>
#define IO(x) _SFR_IO_ADDR(x)
#define MEM(x) _SFR_MEM_ADDR(x)

; PIXEL_PHASE (0-3) sets where the pixel clock's 4-cycle bits fall against the line, and so
; whether each colour byte reaches the latch on the same cycle as its cell's first pixel.
; On the emulated chip 2 is exact. On a real chip it is the number to change, by one at a
; time, if the colours sit a little to the side of the pixels (a thin fringe of the wrong
; colour down one side of every cell).
#ifndef PIXEL_PHASE
#define PIXEL_PHASE 2
#endif
; Cycles in the picture code between the colour latch and the first byte (fixed)
#define PHASE_NOPS 1
; The lowest timer value the entry can read (see vid_sync_start and OCR1B in the sketch)
#define JIT_BASE 131

.macro NOPS n
  .rept \n
    nop
  .endr
.endm

; One cell: latch this cell's colours, queue the next cell's pixels, put its colours on
; port A for the next latch. 32 cycles.
.macro CELL
    sbi  IO(PORTC), 2          ; 2  rising edge: U2 takes the colour byte, as pixel 0 leaves
    cbi  IO(PORTC), 2          ; 2
    ld   r16, X+               ; 2
    sts  MEM(UDR0), r16        ; 2  waits in the buffer until this cell's 8 pixels are out
    ld   r17, Y+               ; 2
    out  IO(PORTA), r17        ; 1
    NOPS 21                    ; 21
.endm

    .section .text
    .global TIMER1_COMPB_vect
TIMER1_COMPB_vect:
    push r24                   ; 2
    in   r24, IO(SREG)         ; 1
    push r24                   ; 2
    lds  r24, vid_kind         ; 2
    tst  r24                   ; 1
    brne 1f                    ; 2 (taken)
    rjmp done
1:  push r25                   ; 2
    push r30                   ; 2
    push r31                   ; 2
    ; take out the entry jitter: the later we got here, the fewer NOPs
    lds  r24, TCNT1L           ; 2
    subi r24, JIT_BASE         ; 1
    andi r24, 31               ; 1
    ldi  r30, pm_lo8(slide)    ; 1
    ldi  r31, pm_hi8(slide)    ; 1
    add  r30, r24              ; 1
    ldi  r25, 0                ; 1
    adc  r31, r25              ; 1
    ijmp                       ; 2
slide:
    NOPS 32
    ; from here on, every cycle is at a fixed point in the line
    lds  r24, vid_kind         ; 2
    cpi  r24, 2                ; 1
    breq picture               ; 2 taken / 1 not

    ; ---- a border line: the border colour in the latch as ink and paper, then unblank at
    ; the same point as a picture line's first pixel (TXD0 idles high: ink)
    lds  r24, vid_border       ; 2
    out  IO(PORTA), r24        ; 1
    sbi  IO(PORTC), 2          ; 2
    cbi  IO(PORTC), 2          ; 2
    NOPS (12 + 2 + 8 + 9 + PHASE_NOPS - 7)
    cbi  IO(PORTD), 6          ; unblank; the next line's start blanks it again
    lds  r24, vid_ready
    tst  r24
    breq 2f
    sbi  IO(PORTD), 7          ; BUS_GPIO1 high: the main computer may send a byte
2:  pop  r31
    pop  r30
    pop  r25
    rjmp done

    ; ---- a picture line
picture:
    push r16                   ; 2
    push r17                   ; 2
    push r26                   ; 2
    push r27                   ; 2
    push r28                   ; 2
    push r29                   ; 2   (12)
    in   r25, IO(PORTD)        ; 1
    andi r25, ~(1 << 6)        ; 1   PORTD with BLANK low
    lds  r26, vid_pix          ; 2
    lds  r27, vid_pix + 1      ; 2
    lds  r28, vid_attr         ; 2
    lds  r29, vid_attr + 1     ; 2   (8)
    ld   r16, X+               ; 2   cell 0's pixels
    ld   r17, Y+               ; 2   and colours
    out  IO(PORTA), r17        ; 1
    sbi  IO(PORTC), 2          ; 2   latched before the line starts
    cbi  IO(PORTC), 2          ; 2   (9)
    NOPS PHASE_NOPS - 1
    ; cell 0: its colours are already latched, so unblank instead, in one cycle (a whole
    ; port write: PD5 and PD1 belong to the timer and the USART, PD7 is low in the line)
    out  IO(PORTD), r25        ; 1   unblank, as pixel 0 leaves
    sts  MEM(UDR0), r16        ; 2   starts shifting as it is written
    NOPS 4                     ; 4
    ld   r16, X+               ; 2
    sts  MEM(UDR0), r16        ; 2
    ld   r17, Y+               ; 2
    out  IO(PORTA), r17        ; 1
    NOPS 19                    ; 19  (the latches come 2 cycles before each byte shifts:
                               ;      the flip-flop's edge then meets the first pixel)
    ; cells 1-30
    .rept 30
    CELL
    .endr
    ; cell 31: no next byte
    sbi  IO(PORTC), 2          ; 2
    cbi  IO(PORTC), 2          ; 2
    NOPS 28                    ; 28
    sbi  IO(PORTD), 6          ; blank, as the last pixel ends
    pop  r29
    pop  r28
    pop  r27
    pop  r26
    pop  r17
    pop  r16
    pop  r31
    pop  r30
    pop  r25
done:
    pop  r24
    out  IO(SREG), r24
    pop  r24
    reti

; ---- line start (timer 1 overflow, as each line's sync starts): blank, busy, then set up
; the line the compare B interrupt will draw, from that line's flags in vid_info (built by
; the sketch). It must be over well before compare B, so it is short: about 60 cycles.
#define LINES 312
; Bytes in the ring buffer at which the card says busy: the rest is room for a byte the
; main computer had started before it saw BUS_GPIO1 drop
#define SPI_FULL 240
#define F_PIC_FIRST 2
#define F_SYNC_SHORT 3
#define F_SYNC_LONG 4
#define F_FRAME 5
#define F_NOT_READY 6
#define HSYNC 94
#define LINE_CYCLES 1280
    .global TIMER1_OVF_vect
TIMER1_OVF_vect:
    sbi  IO(PORTD), 6          ; blank
    cbi  IO(PORTD), 7          ; busy
    push r24
    in   r24, IO(SREG)
    push r24
    push r25
    push r30
    push r31
    lds  r30, vid_line
    lds  r31, vid_line + 1
    adiw r30, 1
    cpi  r30, lo8(LINES)
    ldi  r24, hi8(LINES)
    cpc  r31, r24
    brne 1f
    clr  r30
    clr  r31
    sbi  IO(DDRD), 2           ; line 0: BUS_IRQ low, until line 2
1:  sts  vid_line, r30
    sts  vid_line + 1, r31
    subi r30, lo8(-(vid_info))
    sbci r31, hi8(-(vid_info))
    ld   r25, Z                ; this line's flags
    mov  r24, r25
    andi r24, 3
    sts  vid_kind, r24
    ; OCR1A is double-buffered: this sets the next line's sync pulse
    sbrs r25, F_SYNC_SHORT
    rjmp 2f
    ldi  r24, hi8(HSYNC - 1)
    sts  MEM(OCR1AH), r24
    ldi  r24, lo8(HSYNC - 1)
    sts  MEM(OCR1AL), r24
2:  sbrs r25, F_SYNC_LONG
    rjmp 3f
    ldi  r24, hi8(LINE_CYCLES - HSYNC - 1)
    sts  MEM(OCR1AH), r24
    ldi  r24, lo8(LINE_CYCLES - HSYNC - 1)
    sts  MEM(OCR1AL), r24
3:  sbrs r25, F_FRAME
    rjmp 4f
    cbi  IO(DDRD), 2           ; BUS_IRQ released
    lds  r24, vid_frames
    inc  r24
    sts  vid_frames, r24
4:  sbrs r25, F_PIC_FIRST
    rjmp 5f
    ldi  r24, lo8(pix)         ; the picture's first line
    sts  vid_pix, r24
    ldi  r24, hi8(pix)
    sts  vid_pix + 1, r24
    ldi  r24, lo8(attr)
    sts  vid_attr, r24
    ldi  r24, hi8(attr)
    sts  vid_attr + 1, r24
    clr  r24
    sts  vid_row8, r24
    rjmp 6f
5:  sbrs r25, 1                ; another picture line: the next 32 pixel bytes,
    rjmp 6f
    lds  r30, vid_pix
    lds  r31, vid_pix + 1
    adiw r30, 32
    sts  vid_pix, r30
    sts  vid_pix + 1, r31
    lds  r24, vid_row8         ; and every 8 lines the next row of colours
    inc  r24
    andi r24, 7
    sts  vid_row8, r24
    brne 6f
    lds  r30, vid_attr
    lds  r31, vid_attr + 1
    adiw r30, 32
    sts  vid_attr, r30
    sts  vid_attr + 1, r31
6:  lds  r24, spi_answer       ; an answer for the main computer (READ): BUS_GPIO1 has been
    tst  r24                   ; low since the last line's end, so no byte is coming in that
    breq 12f                   ; writing SPDR could collide with
    out  IO(SPDR), r24
    clr  r24
    sts  spi_answer, r24
12: sbrc r25, F_NOT_READY      ; may the main computer send on this line?
    rjmp 7f
    lds  r24, spi_head
    lds  r30, spi_tail
    sub  r24, r30
    cpi  r24, SPI_FULL         ; not with the buffer nearly full
    brsh 7f
    ldi  r24, 1
    sts  vid_ready, r24
    andi r25, 3                ; a line with nothing to draw: ready now; otherwise compare B
    brne 8f                    ; raises it when it is done
    sbi  IO(PORTD), 7
    rjmp 8f
7:  clr  r24
    sts  vid_ready, r24
8:  pop  r31
    pop  r30
    pop  r25
    pop  r24
    out  IO(SREG), r24
    pop  r24
    reti

; ---- a byte from the main computer: into the ring buffer
    .global SPI_STC_vect
SPI_STC_vect:
    push r24
    in   r24, IO(SREG)
    push r24
    push r25
    push r30
    push r31
    lds  r24, spi_head
    mov  r30, r24
    clr  r31
    subi r30, lo8(-(spi_ring))
    sbci r31, hi8(-(spi_ring))
    in   r25, IO(SPDR)
    st   Z, r25
    inc  r24
    sts  spi_head, r24
    lds  r25, spi_tail         ; nearly full: busy at once, and no more ready until there
    sub  r24, r25              ; is room (the line start checks again)
    cpi  r24, SPI_FULL
    brlo 1f
    cbi  IO(PORTD), 7
    clr  r24
    sts  vid_ready, r24
1:  pop  r31
    pop  r30
    pop  r25
    pop  r24
    out  IO(SREG), r24
    pop  r24
    reti

; Take a byte waiting in SPDR into the ring, as the SPI interrupt does (reading SPSR, then
; SPDR, clears SPIF, so it doesn't come). Uses r24, r25, r30 and r31.
.macro TAKE_BYTE
    in   r24, IO(SPSR)
    sbrs r24, SPIF
    rjmp 2f
    lds  r24, spi_head
    mov  r30, r24
    clr  r31
    subi r30, lo8(-(spi_ring))
    sbci r31, hi8(-(spi_ring))
    in   r25, IO(SPDR)
    st   Z, r25
    inc  r24
    sts  spi_head, r24
    lds  r25, spi_tail
    sub  r24, r25
    cpi  r24, SPI_FULL
    brlo 2f
    clr  r24
    sts  vid_ready, r24        ; nearly full: no ready until there is room
2:
.endm

; Timer 0 runs in step with timer 1 (160 counts of 8 cycles a line); its compare B comes
; 168 cycles before each line ends and drops BUS_GPIO1, so that a byte the main computer
; starts then is in, and read, before the next line's interrupts. On a border line it then
; waits for the border's right edge, the same cycle as the picture's, and blanks: no colour
; may reach the TV during the sync and the black level either side of it. The SPI interrupt
; may be running when it comes, with the main computer sending as fast as it can, and
; hold it off by up to about 50 cycles, and taking a byte in costs 17 more: the wait allows
; for entries up to 79 cycles late.
; BLANK_BASE: the lowest timer value (low byte) the read below can see.
#define BLANK_BASE 102
#define SLIDE 95                // the NOPs: an entry on time skips 16 of them
#ifndef BLANK_TRIM
#define BLANK_TRIM 0
#endif
    .global TIMER0_COMPB_vect
TIMER0_COMPB_vect:
    cbi  IO(PORTD), 7          ; 2  busy (CBI changes no flags)
    push r24                   ; 2
    in   r24, IO(SREG)         ; 1
    push r24                   ; 2
    lds  r24, vid_kind         ; 2
    cpi  r24, 1                ; 1
    breq 1f                    ; 2 (taken: a border line)
    rjmp 9f
1:  push r30                   ; 2
    push r31                   ; 2
    push r25                   ; 2
    ; A byte already in SPDR is taken in first: interrupts are off until the blank, and
    ; the main computer may have one more on the way, sent before BUS_GPIO1 dropped, that
    ; would replace it there.
    TAKE_BYTE
    lds  r24, TCNT1L           ; 2  the later we got here, the fewer NOPs
    subi r24, BLANK_BASE       ; 1
    andi r24, 127              ; 1
    cpi  r24, SLIDE            ; 1  later than the slide allows: blank at once
    brlo 4f                    ; 1 / 2
    ldi  r24, SLIDE            ; 1
4:  ldi  r30, pm_lo8(bslide)   ; 1
    ldi  r31, pm_hi8(bslide)   ; 1
    add  r30, r24              ; 1
    ldi  r24, 0                ; 1
    adc  r31, r24              ; 1
    ijmp                       ; 2
bslide:
    NOPS SLIDE + BLANK_TRIM
    sbi  IO(PORTD), 6          ; blank, on the picture's last cycle
    TAKE_BYTE                  ; and that one, if it came while this waited
    pop  r25
    pop  r31
    pop  r30
9:  pop  r24
    out  IO(SREG), r24
    pop  r24
    reti

; Start timer 1, timer 0 and the USART in master SPI mode together, so that the pixel clock keeps the
; same phase against the line on every line and every power-on (1280 is a multiple of 4).
; Called with interrupts off, the timer stopped and TCNT1 = 0.
    .global vid_sync_start
vid_sync_start:
    ldi  r24, 1
    sts  MEM(UBRR0H), r1       ; the baud rate first: 20 MHz / 4 = 5 MHz
    sts  MEM(UBRR0L), r24
    ldi  r24, (1 << UMSEL01) | (1 << UMSEL00)
    ldi  r22, (1 << TXEN0)
    ldi  r25, (1 << WGM13) | (1 << WGM12) | (1 << CS10)
    ldi  r23, (1 << CS01)
    sts  MEM(UCSR0C), r24      ; 2  master SPI mode: the pixel clock starts here, from the
    sts  MEM(UCSR0B), r22      ; 2  same point whatever ran before (the transmitter's divide
    NOPS PIXEL_PHASE           ;    by 2 isn't reset by a UBRR write)
    sts  MEM(TCCR1B), r25      ; 2  timer 1 at full speed
    out  IO(TCCR0B), r23       ; 1  timer 0 at 1/8, 3 cycles behind timer 1 (TCNT0 set for it)
    ret
