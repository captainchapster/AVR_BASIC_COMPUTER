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

; ======================================================================== VGA
; 640 x 480 at 60 Hz, as a VGA monitor takes it: 640 cycles a line (31.25 kHz), 525 lines
; (59.5 Hz). Timer 1 makes the horizontal sync on OC1A (low for cycles 0-79), PD4 the vertical
; sync (low on lines 0 and 1), and timer 2's OC2B the blanking (low, showing the picture, from
; cycle 112 to 624 of the visible lines 35-514). The picture's pixels go out at 10 MHz, USART0's
; fastest, 2 cycles each: 256 of them fill the 512 cycles. Each of its 192 lines is drawn
; twice, on 384 of the 480 lines, with 48 lines of border above and below.
;
; A cell of 8 pixels is now only 16 cycles, too few for the interrupt per line the TV uses: the
; picture's 384 lines are drawn by vga_picture, which the line interrupt calls just before
; them and which returns after them, with interrupts off. It waits for each line's start
; (timer 1's overflow flag), reads the timer to take out the wait's jitter, and then every
; cycle of the line is counted. The main computer may not send meanwhile (BUS_GPIO1 is low).

#define VLINES 525
#define V_VISIBLE 0             // vid_info bits on VGA (the sketch builds the table)
#define V_VSYNC 1
#define V_IRQ 2
#define V_FRAME 3
#define V_NOT_READY 4
#define V_PICTURE 5             // the picture starts after this line: draw it
#define VGA_PIC_LAST 466        // the picture's last line
; Cycles from the end of the slide to the first pixel byte's write, and between the two
; first bytes' writes and cell 1's latch: set so that the first pixel leaves on cycle 112, as
; the blanking ends, and each latch comes as its cell's first pixel leaves (see cardemu)
#ifndef VGA_LEAD
#define VGA_LEAD 75
#endif
#ifndef VGA_N1
#define VGA_N1 11
#endif
#define VJIT_BASE 4             // the lowest timer value the read after the wait can see

; One cell: latch this cell's colours, queue the next cell's pixels, put its colours on
; port A for the next latch. 16 cycles.
.macro VCELL
    sbi  IO(PORTC), 2          ; 2  U2 takes the colour byte, as the cell's first pixel leaves
    cbi  IO(PORTC), 2          ; 2
    ld   r16, X+               ; 2
    sts  MEM(UDR0), r16        ; 2  waits in the buffer until this cell's 8 pixels are out
    ld   r17, Y+               ; 2
    out  IO(PORTA), r17        ; 1
    NOPS 5                     ; 5
.endm

; ---- each line, at its end (timer 1 at TOP: in this mode ICF1 is set there, with no capture):
; the next line's sync, blanking, border colours and bus lines
    .global TIMER1_CAPT_vect
TIMER1_CAPT_vect:
    push r24
    in   r24, IO(SREG)
    push r24
    push r25
    push r30
    push r31
    lds  r30, vid_line
    lds  r31, vid_line + 1
    adiw r30, 1
    cpi  r30, lo8(VLINES)
    ldi  r24, hi8(VLINES)
    cpc  r31, r24
    brne 1f
    clr  r30
    clr  r31
1:  sts  vid_line, r30
    sts  vid_line + 1, r31
    subi r30, lo8(-(vid_info))
    sbci r31, hi8(-(vid_info))
    ld   r25, Z                ; the line's flags
    ; a visible line: timer 2 does the blanking, and the latch holds the border's colours
    ; (TXD0 idles high: ink). Both change here, before cycle 112, while the output is black
    lds  r24, TCCR2A
    andi r24, 0x0F
    sbrs r25, V_VISIBLE
    rjmp 2f
    ori  r24, (1 << COM2B1) | (1 << COM2B0)
    lds  r30, vid_border
    out  IO(PORTA), r30
    sbi  IO(PORTC), 2
    cbi  IO(PORTC), 2
2:  sts  TCCR2A, r24           ; (on the others PD6, high, blanks)
    sbrc r25, V_VSYNC
    cbi  IO(PORTD), 4          ; vertical sync
    sbrs r25, V_VSYNC
    sbi  IO(PORTD), 4
    sbrc r25, V_IRQ
    sbi  IO(DDRD), 2           ; BUS_IRQ low
    sbrs r25, V_IRQ
    cbi  IO(DDRD), 2
    sbrs r25, V_FRAME
    rjmp 3f
    lds  r24, vid_frames
    inc  r24
    sts  vid_frames, r24
3:  sbrc r25, V_NOT_READY      ; may the main computer send on this line?
    rjmp 8f
    lds  r24, spi_answer       ; an answer for READ goes into SPDR only after a whole line
    tst  r24                   ; with BUS_GPIO1 low, when no byte can be coming in
    breq 5f
    lds  r24, vid_answer_wait
    tst  r24
    brne 4f
    ldi  r24, 1
    sts  vid_answer_wait, r24
    rjmp 8f                    ; this line: busy
4:  lds  r24, spi_answer
    out  IO(SPDR), r24
    clr  r24
    sts  spi_answer, r24
    sts  vid_answer_wait, r24
5:  lds  r24, spi_head
    lds  r30, spi_tail
    sub  r24, r30
    cpi  r24, SPI_FULL         ; not with the buffer nearly full
    brsh 8f
    sbi  IO(PORTD), 7          ; BUS_GPIO1 high: the main computer may send
    rjmp 9f
8:  cbi  IO(PORTD), 7
9:  sbrc r25, V_PICTURE
    rcall vga_picture
    pop  r31
    pop  r30
    pop  r25
    pop  r24
    out  IO(SREG), r24
    pop  r24
    reti

; ---- the picture's 384 lines. Called with r24, r25, r30 and r31 saved, interrupts off, early
; in the line before the picture's first.
vga_picture:
    push r16
    push r17
    push r18
    push r19
    push r26
    push r27
    push r28
    push r29
    TAKE_BYTE                  ; one the main computer started before BUS_GPIO1 dropped
    ldi  r26, lo8(pix)
    ldi  r27, hi8(pix)
    ldi  r28, lo8(attr)
    ldi  r29, hi8(attr)
    ldi  r18, 0                ; the line within the row of cells, 0-15 (each pixel line twice)
    ldi  r19, 24               ; rows of cells to go
    ldi  r24, 1 << TOV1
    out  IO(TIFR1), r24        ; this line's start has gone by
vline:
1:  sbis IO(TIFR1), TOV1       ; wait for the line's start
    rjmp 1b
    ldi  r24, 1 << TOV1        ; 1
    out  IO(TIFR1), r24        ; 1
    lds  r24, TCNT1L           ; 2  the later we saw it, the fewer NOPs
    subi r24, VJIT_BASE        ; 1
    andi r24, 7                ; 1
    ldi  r30, pm_lo8(vslide)   ; 1
    ldi  r31, pm_hi8(vslide)   ; 1
    add  r30, r24              ; 1
    ldi  r24, 0                ; 1
    adc  r31, r24              ; 1
    ijmp                       ; 2
vslide:
    NOPS 8
    ; from here on, every cycle is at a fixed point in the line
    ld   r16, X+               ; 2  cell 0's pixels
    ld   r17, Y+               ; 2  and colours, latched before the line starts
    out  IO(PORTA), r17        ; 1
    sbi  IO(PORTC), 2          ; 2
    cbi  IO(PORTC), 2          ; 2
    ld   r17, Y+               ; 2  cell 1's colours
    out  IO(PORTA), r17        ; 1
    NOPS VGA_LEAD
    sts  MEM(UDR0), r16        ; 2  cell 0 starts shifting, as the blanking ends
    ld   r16, X+               ; 2
    sts  MEM(UDR0), r16        ; 2  cell 1's pixels wait in the buffer
    NOPS VGA_N1
    .rept 30                   ; cells 1-30
    VCELL
    .endr
    sbi  IO(PORTC), 2          ; cell 31's colours
    cbi  IO(PORTC), 2
    ; while cell 31 shifts out: the next line's bytes. The first line of a pair draws the same
    ; pixels again; only the last of a cell row's 16 lines moves on to the next row's colours.
    sbrs r18, 0
    sbiw r26, 32
    cpi  r18, 15
    breq 2f
    sbiw r28, 32
    inc  r18
    rjmp vline
2:  ldi  r18, 0
    dec  r19
    breq 3f
    rjmp vline
3:  ; done. Wait for the next line's start: its line interrupt, already flagged, comes as
    ; this returns, for line 467
1:  sbis IO(TIFR1), TOV1
    rjmp 1b
    ldi  r24, 1 << TOV1
    out  IO(TIFR1), r24
    ldi  r24, 1 << OCF0B       ; the ready-drop flagged during the picture is old
    out  IO(TIFR0), r24
    ldi  r24, lo8(VGA_PIC_LAST)
    sts  vid_line, r24
    ldi  r24, hi8(VGA_PIC_LAST)
    sts  vid_line + 1, r24
    pop  r29
    pop  r28
    pop  r27
    pop  r26
    pop  r19
    pop  r18
    pop  r17
    pop  r16
    ret

; Start timers 0-2 and the USART (master SPI mode, 10 MHz) together, so that the pixel clock and
; the blanking keep the same phase against the line on every line and every power-on. Timer 2's
; prescaler isn't reset by starting it: GTCCR's TSM holds all three, prescalers cleared, until
; it is cleared. Called with interrupts off, the timers set up and TCNT1 = 0.
#ifndef VGA_PIXEL_PHASE
#define VGA_PIXEL_PHASE 0
#endif
    .global vga_sync_start
vga_sync_start:
    ldi  r24, (1 << TSM) | (1 << PSRASY) | (1 << PSRSYNC)
    out  IO(GTCCR), r24
    ldi  r24, (1 << WGM13) | (1 << WGM12) | (1 << CS10)
    sts  MEM(TCCR1B), r24      ; timer 1 at full speed, held
    ldi  r24, (1 << WGM22) | (1 << CS21)
    sts  MEM(TCCR2B), r24      ; timer 2 at 1/8, held
    ldi  r24, (1 << CS01)
    out  IO(TCCR0B), r24       ; timer 0 at 1/8, held
    sts  MEM(UBRR0H), r1       ; 20 MHz / 2 = 10 MHz
    sts  MEM(UBRR0L), r1
    ldi  r24, (1 << UMSEL01) | (1 << UMSEL00)
    sts  MEM(UCSR0C), r24
    ldi  r24, (1 << TXEN0)
    sts  MEM(UCSR0B), r24      ; the pixel clock starts here
    NOPS VGA_PIXEL_PHASE
    out  IO(GTCCR), r1         ; and the timers here, together
    ret
