////////////////////////////////////////////////////////////////////////////////
// 1284 BASIC — Single Chip Computer
// An extension of TinyBASIC Plus, optimised for the 1284 AVR chip
// Authors: Mike Field <hamster@snap.net.nz>, Scott Lawrence <yorgle@gmail.com>,
// Dan, Alex Higgins
// AI assistance from CLAUDE CODE & GEMINI
// See CHANGELOG.md for full version history.
////////////////////////////////////////////////////////////////////////////////

#define kVersion "v1.6"

/*
* Additional Libraries
*/
// TVout
#include <TVout.h>
#include <video_gen.h>
#include <font4x6.h>
#include <font6x8.h>
#include <font8x8.h>
#include <font8x8ext.h>
#include <fontALL.h>
// PS2 Keyboard
#include <PS2uartKeyboard.h>

PS2uartKeyboard keyboard;
TVout TV;

// The Arduino tools put a prototype of every function here, before the rest of
// the code, so the types the built-in apps (apps.ino) pass around are named first.
struct wp_t;
struct sh_t;
struct sh_expr;


////////////////////////////////////////////////////////////////////////////////
// Feature configuration — uncomment a line to enable that feature.

#define ENABLE_FILEIO         // SD card LOAD/SAVE/FILES support (+9KB flash)
#define ENABLE_TONES          // piezo buzzer TONE/TONEW/NOTONE support (+1.5KB flash)

#define ENABLE_EEPROM         // internal/external EEPROM save/load (disable for non-AVR)

// Font selection — changed at runtime via SETTINGS (persisted to EEPROM).
// These tables are indexed by settings_t.font (0..3).
static const unsigned char * const font_table[]   = { font4x6, font6x8, font8x8, font8x8ext };
static const uint8_t               font_w_table[] = { 4, 6, 8, 8 };
static const uint8_t               font_h_table[] = { 6, 8, 8, 8 };
static const unsigned char *g_font_ptr = font6x8;  // updated by settings_apply()
static uint8_t              g_font_w   = 6;
static uint8_t              g_font_h   = 8;
#define DISPLAY_FONT g_font_ptr
#define FONT_W       g_font_w
#define FONT_H       g_font_h

// Composite video position tuning — adjust if your monitor shows large borders.
// Both are optional: comment them out to use TVout's auto-calculated defaults.
//
// DISPLAY_H_START_US  — horizontal output start time in µs after the sync pulse.
//   TVout PAL default ≈ 12.5 µs.  Lower = image shifts left (shrinks left border).
//   Safe range: 10–14.  At 16 MHz / 3c render: 1 µs ≈ 5 pixels of shift.
//
// DISPLAY_V_START_LINE — first rendered scan line (0-based within the PAL frame).
//   TVout auto-centres at ≈ line 44 for 224 vres, leaving a large top gap.
//   Lower = image shifts up.  Safe range: 10–50.
//
// #define DISPLAY_H_START_US   10
// #define DISPLAY_V_START_LINE 24

////////////////////////////////////////////////////////////////////////////////

#include <avr/pgmspace.h>

#ifdef ENABLE_EEPROM
#include <EEPROM.h>
#include <SPI.h>
#include <spieeprom.h>
long eepos = 0;
long eepos_end = 0x7FFFL;  // upper bound for reads; set before each ELOAD
SPIEEPROM disk1(0);        // Type 0 = 16-bit address (25LC640)
boolean use_ecard = false; // set at runtime: true = external SPI EEPROM, false = internal
// Slot layout: last 4 bytes of usable area = [magic][slot_count][0x00][0x00]
// External usable area: 0..(8192-5), header at (8192-4)..(8192-1)
// Internal usable area: 0..(SETTINGS_ADDR-5), header at (SETTINGS_ADDR-4)..(SETTINGS_ADDR-1)
#define EE_MAGIC    0xB5
#define EE_DATA_MARK 0x01   // first byte of a slot saved by EWRITE: then a 2-byte length, then the data
#define EE_EXT_DATA (8192 - 4)
#define EE_INT_DATA (SETTINGS_ADDR - 4)
#endif

#ifdef ENABLE_FILEIO
#include <SD.h>
#include <SPI.h>
#define kSD_CS   4
#define kSD_Fail 0
#define kSD_OK   1
File fp;
#endif

// kRamSize: size of the program[] array that holds the BASIC program,
// the software FOR/GOSUB stack, and the 26 variables.
//
// IMPORTANT: kRamStaticUsage is NOT the "Global variables use X bytes" figure
// from the Arduino compiler — that number already includes program[] itself.
// kRamStaticUsage is simply: RAMEND - desired_program_array_size.
// It is chosen so that the remaining SRAM comfortably fits the C call stack,
// TVout's dynamically-allocated video buffer, and ISR stack frames.
//
// To recalibrate after changing libraries:
//   1. Boot and note the "N bytes free" BASIC message.
//   2. free = kRamSize - STACK_SIZE - 27*VAR_SIZE - 26*STRING_SIZE - kRamFileIO (already baked in)
//   3. Adjust kRamStaticUsage until the reported free matches expectation.
//
// Current calibration (ATmega 1284p @ 16 MHz, 208x224 framebuffer, font6x8,
//   ENABLE_TONES, ENABLE_FILEIO, 26 string vars):
//   TVout framebuffer: 26 bytes/row × 224 rows = 5824 bytes (heap-allocated).
//   26 bytes/row (208px) is the hard limit at 16 MHz — 28+ bytes causes render_line3c to overrun
//   the 1024-cycle Timer1 period, locking out Timer0 ISR and breaking millis()/delay().
//   5699 bytes free  (was 7732 before ENABLE_FILEIO + string vars)
#define kRamStaticUsage 8838

#ifdef ENABLE_FILEIO
#define kRamFileIO 1100
#else
#define kRamFileIO 0
#endif

#ifdef ENABLE_TONES
#define kRamTones 40
#else
#define kRamTones 0
#endif

#define kRamSize (RAMEND - kRamStaticUsage - kRamFileIO - kRamTones)

#ifdef ENABLE_FILEIO
void cmd_Files(void);
#endif

////////////////////

#ifdef ENABLE_FILEIO
char * filenameWord(void);
static int initSD(void);
#endif

boolean inhibitOutput = false;
static boolean runAfterLoad = false;
static boolean triggerRun = false;
static int16_t g_load_line_count = -1;  // >=0 after a load completes: triggers "N LINES LOADED" + READY.

// these will select, at runtime, where IO happens through for load/save
enum {
  kStreamSerial = 0,
  kStreamEEProm,
  kStreamFile,
  kStreamMemory
};
static unsigned char inStream = kStreamSerial;
static unsigned char outStream = kStreamSerial;
static const char * memPtr = NULL;
static unsigned char *data_ptr = NULL;  // DATA/READ pointer; NULL = search from program_start

// ---- Built-in demo library (flash storage) ----------------------------------

static const char demo0_name[] PROGMEM = "LUNAR LANDER";
static const char demo1_name[] PROGMEM = "BOUNCE BALL";
static const char demo2_name[] PROGMEM = "RANDOM CIRCLES";
static const char demo3_name[] PROGMEM = "RANDOM LINES";
static const char demo4_name[] PROGMEM = "SIERPINSKI";
static const char demo5_name[] PROGMEM = "SPACE INVADERS";
static const char demo6_name[] PROGMEM = "GAME OF LIFE";
#ifdef ENABLE_TONES
static const char demo7_name[] PROGMEM = "ODE TO JOY";
static const char demo8_name[] PROGMEM = "PIANO";
static const char demo9_name[] PROGMEM = "SOUND EFFECTS";
static const char demo10_name[] PROGMEM = "SIMON";
static const char demo11_name[] PROGMEM = "JUKEBOX";
static const char demo12_name[] PROGMEM = "MUSIC MACHINE";
#endif

static const char prog_lander[] PROGMEM =
"10 CLS\n"
"20 SDEF 1, $3C, $42, $BD, $81, $A5, $81, $42, $3C\n"
"30 SDEF 2, $18, $18, $3C, $3C, $7E, $7E, $DB, $00\n"
"40 SDEF 3, $10, $38, $54, $10, $10, $00, $00, $00\n"
"50 LOCATE 2,5: PRINT \"LUNAR LANDER: SPRITE\"\n"
"60 LOCATE 5,2: PRINT \"KEYS 0-5: THRUST\"\n"
"70 LOCATE 6,2: PRINT \"SPACE: MAX THRUST\"\n"
"80 LOCATE 8,2: PRINT \"LND VEL < 5 TO WIN\"\n"
"90 LOCATE 11,5: PRINT \"PRESS ANY KEY...\"\n"
"100 K = INKEY(): IF K = 0 THEN 100\n"
"110 CLS: Y = 2000: X = 100: V = 0: F = 500: G = 5: T = 0: O = 0\n"
"120 SPRITE 1, X, Y/100, 1: SPRITE 2, X, Y/100+8, 1\n"
"130 \n"
"140 LINE 0,222,207,222\n"
"150 WHILE Y < 20000\n"
"160 LOCATE 0,0: PRINT \"ALT:\";(20000-Y)/100;\" VEL:\";V/10;\" FUEL:\";F;\"  \"\n"
"170 K = INKEY()\n"
"180 IF K >= 48 AND K <= 53 THEN T = K - 48\n"
"190 IF K = 32 THEN T = 5\n"
"200 IF T > F THEN T = F\n"
"210 IF T > 0 THEN F = F - T\n"
"220 SPRITE 1, X, Y/100, 2: SPRITE 2, X, Y/100+8, 2\n"
"230 IF O > 0 THEN SPRITE 3, X, Y/100+14, 2\n"
"240 V = V + G - (T * 3): Y = Y + V\n"
"250 IF Y < 0 THEN Y = 0: V = 0\n"
"260 SPRITE 1, X, Y/100, 2: SPRITE 2, X, Y/100+8, 2\n"
"270 IF T > 0 THEN SPRITE 3, X, Y/100+14, 2\n"
"280 O = T: DELAY 50\n"
"290 WEND\n"
"300 SPRITE 1, X, Y/100, 1: SPRITE 2, X, Y/100+8, 1\n"
"310 IF V <= 50 AND X > 50 AND X < 102 THEN GOSUB 400 ELSE GOSUB 500\n"
"320 LOCATE 20,5: PRINT \"PLAY AGAIN? (Y/N)\"\n"
"330 K = INKEY(): IF K = 0 THEN 330\n"
"340 IF K = 89 OR K = 121 THEN 110\n"
"350 END\n"
"400 LOCATE 15,4: PRINT \"CLEAN LANDING! VEL:\";V/10;\".\";V%10: RETURN\n"
"500 LOCATE 15,4: PRINT \"CRASH! MISSION FAILED.\": RETURN\n";

static const char prog_bounce[] PROGMEM =
"10 CLS\n"
"20 SDEF 1,$18,$3C,$7E,$FF,$FF,$7E,$3C,$18\n"
"30 X=50: Y=50: D=3: E=2\n"
"40 SPRITE 1,X,Y,1\n"
"50 K=INKEY(): IF K<>0 THEN END\n"
"60 SPRITE 1,X,Y,2\n"
"70 X=X+D: Y=Y+E\n"
#ifdef ENABLE_TONES
"80 IF X<0 THEN D=ABS(D): TONE 440,15\n"
"90 IF X>199 THEN D=0-ABS(D): TONE 440,15\n"
"100 IF Y<0 THEN E=ABS(E): TONE 330,15\n"
"110 IF Y>215 THEN E=0-ABS(E): TONE 330,15\n"
#else
"80 IF X<0 THEN D=ABS(D)\n"
"90 IF X>199 THEN D=0-ABS(D)\n"
"100 IF Y<0 THEN E=ABS(E)\n"
"110 IF Y>215 THEN E=0-ABS(E)\n"
#endif
"120 SPRITE 1,X,Y,2\n"
"130 DELAY 16\n"
"140 GOTO 50\n";

static const char prog_circles[] PROGMEM =
"10 CLS\n"
"20 RSEED MILLIS()\n"
"30 WHILE INKEY()=0\n"
"40 X=RND(170)+18\n"
"50 Y=RND(178)+22\n"
"60 R=RND(18)+4\n"
"70 CIRCLE X,Y,R\n"
"80 WEND\n"
"90 CLS\n";

static const char prog_lines[] PROGMEM =
"10 CLS\n"
"20 RSEED MILLIS()\n"
"30 WHILE INKEY()=0\n"
"40 LINE RND(207),RND(223),RND(207),RND(223)\n"
"50 WEND\n"
"60 CLS\n";

static const char prog_sierpinski[] PROGMEM =
"10 CLS\n"
"20 X=103: Y=110\n"
"30 RSEED MILLIS()\n"
"40 FOR I=1 TO 6000\n"
"50 R=RND(3)+1\n"
"60 IF R=1 THEN X=(X+103)/2: Y=(Y+4)/2\n"
"70 IF R=2 THEN X=(X+4)/2: Y=(Y+219)/2\n"
"80 IF R=3 THEN X=(X+203)/2: Y=(Y+219)/2\n"
"90 PIXEL X,Y\n"
"100 NEXT I\n"
"110 WHILE INKEY()=0: WEND\n"
"120 CLS\n";

static const char prog_invaders[] PROGMEM =
"10 REM ** SPACE INVADERS **\n"
"20 CLS\n"
"30 SDEF 1,$18,$3C,$7E,$FF,$24,$24,$00,$00\n"
"40 SDEF 2,$3C,$7E,$DB,$FF,$66,$81,$42,$00\n"
"50 SDEF 3,$18,$18,$18,$00,$00,$00,$00,$00\n"
"60 LOCATE 3,10: PRINT \"SPACE INVADERS\"\n"
"70 LOCATE 5,8: PRINT \"Z=LEFT  X=RIGHT\"\n"
"80 LOCATE 6,9: PRINT \"SPACE=FIRE\"\n"
"90 LOCATE 9,9: PRINT \"PRESS ANY KEY\"\n"
"100 K=INKEY(): IF K=0 THEN 100\n"
"110 CLS: S=0: L=3\n"
"120 GOSUB 800\n"
"130 LOCATE 0,0: PRINT \"SCORE:\";S;\"  LIVES:\";L\n"
"140 WHILE L>0\n"
"150 K=INKEY()\n"
"160 SPRITE 1,X,210,2\n"
"170 IF F>0 THEN SPRITE 3,B,C,2\n"
"180 IF G>0 THEN SPRITE 3,U,W,2\n"
"190 M=2: GOSUB 900\n"
"200 IF K=122 AND X>2 THEN X=X-3\n"
"210 IF K=120 AND X<196 THEN X=X+3\n"
"220 IF K=32 AND F=0 THEN F=1: B=X+3: C=202\n"
"230 IF F>0 THEN C=C-5\n"
"240 IF C<8 THEN F=0\n"
"250 IF G>0 THEN W=W+4\n"
"260 IF W>223 THEN G=0\n"
"270 IF G=0 AND I>0 AND RND(25)=0 THEN G=1: U=V+RND(65): W=Y+8\n"
"280 V=V+D\n"
"290 IF V<2 OR V>131 THEN D=-D: Y=Y+8: V=V+D\n"
"300 H=0\n"
"310 IF F>0 AND C>=Y AND C<=Y+7 THEN GOSUB 950\n"
"320 IF H>0 THEN F=0: S=S+10: LOCATE 0,0: PRINT \"SCORE:\";S;\"  LIVES:\";L\n"
"330 IF G>0 AND W>=210 AND W<=218 AND U+4>=X AND U<=X+7 THEN G=0: L=L-1: LOCATE 0,0: PRINT \"SCORE:\";S;\"  LIVES:\";L: DELAY 300\n"
"340 IF I>0 THEN 440\n"
"350 GOSUB 800\n"
"360 LOCATE 0,0: PRINT \"SCORE:\";S;\"  LIVES:\";L\n"
"370 DELAY 500\n"
"380 GOTO 150\n"
"440 M=2: GOSUB 900\n"
"450 SPRITE 1,X,210,2\n"
"460 IF F>0 THEN SPRITE 3,B,C,2\n"
"470 IF G>0 THEN SPRITE 3,U,W,2\n"
"480 IF Y>192 THEN L=0\n"
"490 DELAY 35\n"
"500 WEND\n"
"510 CLS\n"
"520 LOCATE 8,7: PRINT \"** GAME OVER **\"\n"
"530 LOCATE 10,8: PRINT \"SCORE: \";S\n"
"540 LOCATE 13,6: PRINT \"PLAY AGAIN? Y/N\"\n"
"550 K=INKEY(): IF K=0 THEN 550\n"
"560 IF K=89 OR K=121 THEN CLS: S=0: L=3: GOSUB 800: LOCATE 0,0: PRINT \"SCORE:\";S;\"  LIVES:\";L: GOTO 140\n"
"570 END\n"
"800 I=31: V=68: Y=50: D=2: F=0: G=0: X=96\n"
"810 M=2: GOSUB 900\n"
"820 SPRITE 1,X,210,2\n"
"830 RETURN\n"
"900 P=1: FOR N=0 TO 4\n"
"910 IF (I AND P)>0 THEN SPRITE 2,V+N*16,Y,M\n"
"920 P=P*2\n"
"930 NEXT N\n"
"940 RETURN\n"
"950 P=1: FOR N=0 TO 4\n"
"960 IF (I AND P)>0 AND B>=V+N*16 AND B<=V+N*16+7 THEN H=1: I=I-(I AND P)\n"
"970 P=P*2\n"
"980 NEXT N\n"
"990 RETURN\n";

static const char prog_gol[] PROGMEM =
"10 CLS\n"
"20 LOCATE 3,11: PRINT \"GAME OF LIFE\"\n"
"30 LOCATE 5,10: PRINT \"16 X 14 GRID\"\n"
"40 LOCATE 7,6: PRINT \"ANY KEY TO START\"\n"
"50 K=INKEY(): IF K=0 THEN 50\n"
"60 CLS: DIM G(224): DIM N(224): DIM V(18)\n"
"70 FOR I=0 TO 17: READ V(I): NEXT I\n"
"80 DATA 0,0,0,1,0,0,0,0,0,0,0,1,1,0,0,0,0,0\n"
"90 SDEF 1,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF\n"
"100 RSEED MILLIS()\n"
"110 FOR I=0 TO 223: G(I)=RND(2): NEXT I\n"
"120 FOR Y=0 TO 13: FOR X=0 TO 15\n"
"130 IF G(Y*16+X)=1 THEN SPRITE 1,X*8+40,Y*8+24,1\n"
"140 NEXT X: NEXT Y\n"
"150 BOX 38,22,132,116,1\n"
"160 T=0\n"
"170 K=INKEY(): IF K<>0 THEN END\n"
"180 FOR Y=0 TO 13: FOR X=0 TO 15\n"
"190 I=Y*16+X: J=I-X: L=(X+15)%16: M=(X+1)%16\n"
"200 P=(Y+13)%14*16: Q=(Y+1)%14*16\n"
"210 A=G(P+L)+G(P+X)+G(P+M)+G(J+L)+G(J+M)+G(Q+L)+G(Q+X)+G(Q+M)\n"
"220 N(I)=V(G(I)*9+A)\n"
"230 NEXT X: NEXT Y\n"
"240 FOR Y=0 TO 13: FOR X=0 TO 15\n"
"250 I=Y*16+X\n"
"260 IF N(I)<>G(I) THEN SPRITE 1,X*8+40,Y*8+24,N(I)\n"
"270 G(I)=N(I)\n"
"280 NEXT X: NEXT Y\n"
"290 T=T+1: LOCATE 27,5: PRINT \"GEN:\";T;\"   \";\n"
"300 GOTO 170\n";

#ifdef ENABLE_TONES
static const char prog_ode[] PROGMEM =
"10 CLS\n"
"20 LOCATE 12,12: PRINT \"ODE TO JOY\"\n"
"30 LOCATE 14,10: PRINT \"BEETHOVEN 1824\"\n"
"40 LOCATE 17,9: PRINT \"ANY KEY TO STOP\"\n"
"50 WHILE INKEY()=0\n"
"60 TONEW 330,300: TONEW 330,300: TONEW 349,300: TONEW 392,300\n"
"70 TONEW 392,300: TONEW 349,300: TONEW 330,300: TONEW 294,300\n"
"80 TONEW 262,300: TONEW 262,300: TONEW 294,300: TONEW 330,300\n"
"90 TONEW 330,450: TONEW 294,150: TONEW 294,600: DELAY 50\n"
"100 TONEW 330,300: TONEW 330,300: TONEW 349,300: TONEW 392,300\n"
"110 TONEW 392,300: TONEW 349,300: TONEW 330,300: TONEW 294,300\n"
"120 TONEW 262,300: TONEW 262,300: TONEW 294,300: TONEW 330,300\n"
"130 TONEW 294,450: TONEW 262,150: TONEW 262,600: DELAY 300\n"
"140 WEND\n"
"150 CLS\n";

static const char prog_piano[] PROGMEM =
"10 CLS: DIM F(13): DIM M(26): DIM P(13)\n"
"20 FOR I=0 TO 12: READ F(I): NEXT I\n"
"30 DATA 262,277,294,311,330,349,370,392,415,440,466,494,523\n"
"40 FOR I=0 TO 25: READ M(I): NEXT I\n"
"50 DATA 1,0,0,5,4,6,8,10,0,12,13,0,0,0,0,0,0,0,3,7,11,0,2,0,9,0\n"
"60 FOR I=0 TO 12: READ P(I): NEXT I\n"
"70 DATA 12,27,36,51,60,84,99,108,123,132,147,156,180\n"
"80 LOCATE 0,13: PRINT \"PIANO\"\n"
"90 LOCATE 2,1: PRINT \"WHITE KEYS  A S D F G H J K\"\n"
"100 LOCATE 3,1: PRINT \"BLACK KEYS   W E   T Y U\"\n"
"110 LOCATE 4,1: PRINT \"OCTAVE 1 2 3      ESC STOPS\"\n"
"120 FOR I=0 TO 8: LINE 8+I*24,70,8+I*24,180: NEXT I\n"
"130 LINE 8,70,200,70: LINE 8,180,200,180\n"
"140 FOR I=0 TO 5\n"
"150 IF I=2 THEN 180\n"
"160 X=25+I*24\n"
"170 FOR J=0 TO 14: LINE X+J,70,X+J,135: NEXT J\n"
"180 NEXT I\n"
"190 O=2: N$=\"C C#D D#E F F#G G#A A#B C \"\n"
"200 LOCATE 25,1: PRINT \"OCTAVE \";O\n"
"210 K=INKEY(): IF K=0 THEN 210\n"
"220 IF K>96 THEN K=K-32\n"
"230 IF K>48 AND K<52 THEN O=K-48: GOTO 200\n"
"240 IF K<65 OR K>90 THEN 210\n"
"250 S=M(K-65)-1: IF S<0 THEN 210\n"
"260 X=P(S): Y=150: W=16\n"
"270 IF X%24<>12 THEN Y=100: W=10\n"
"280 BOX X,Y,W,20,2: BOX X+1,Y+1,W-2,18,2\n"
"290 LOCATE 25,20: PRINT \"NOTE \";MID$(N$,S*2+1,2)\n"
"300 G=F(S): IF O=1 THEN G=G/2\n"
"305 IF O=3 THEN G=G*2\n"
"306 TONEW G,180\n"
"310 BOX X,Y,W,20,2: BOX X+1,Y+1,W-2,18,2\n"
"320 GOTO 210\n";

static const char prog_soundfx[] PROGMEM =
"10 GOSUB 20: GOTO 90\n"
"20 CLS: LOCATE 0,9: PRINT \"SOUND EFFECTS\"\n"
"30 LOCATE 2,2: PRINT \"1 LASER       2 EXPLOSION\"\n"
"40 LOCATE 3,2: PRINT \"3 SIREN       4 COIN\"\n"
"50 LOCATE 4,2: PRINT \"5 POWER UP    6 JUMP\"\n"
"60 LOCATE 5,2: PRINT \"7 UFO         8 TELEPHONE\"\n"
"70 LOCATE 6,2: PRINT \"9 GAME OVER   ESC STOPS\"\n"
"80 LOCATE 8,1: PRINT \"PITCH\": BOX 0,74,207,149: RETURN\n"
"90 K=INKEY(): IF K<49 OR K>57 THEN 90\n"
"100 GOSUB 20: LOCATE 8,7: PRINT \"- PLAYING\"\n"
"110 X=2: ON K-48 GOSUB 200,300,400,500,600,700,800,900,1000\n"
"120 NOTONE: LOCATE 8,7: PRINT \"         \": GOTO 90\n"
"190 ' play F for D ms and plot it\n"
"191 TONE F,D+40: X=X+2: IF X<205 THEN LINE X-1,220-F/14,X,220-F/14\n"
"192 DELAY D: RETURN\n"
"200 D=4: FOR F=1800 TO 200 STEP -40: GOSUB 191: NEXT F: RETURN\n"
"300 D=10: FOR I=0 TO 70: F=40+RND(400-I*5): GOSUB 191: NEXT I: RETURN\n"
"400 D=4: FOR R=1 TO 3: FOR F=600 TO 1300 STEP 25: GOSUB 191: NEXT F\n"
"410 FOR F=1300 TO 600 STEP -25: GOSUB 191: NEXT F: NEXT R: RETURN\n"
"500 D=80: F=988: GOSUB 191: D=300: F=1319: GOSUB 191: RETURN\n"
"600 D=25: FOR F=300 TO 1200 STEP 60: GOSUB 191: F=F*5/4: GOSUB 191: F=F*4/5: NEXT F: RETURN\n"
"700 D=8: FOR F=250 TO 1000 STEP 35: GOSUB 191: NEXT F: RETURN\n"
"800 D=8: FOR A=0 TO 720 STEP 10: F=800+SIN(A)*4: GOSUB 191: NEXT A: RETURN\n"
"900 FOR R=1 TO 2: D=20: FOR I=1 TO 12: F=1400: GOSUB 191: F=1000: GOSUB 191: NEXT I\n"
"910 NOTONE: DELAY 400: NEXT R: RETURN\n"
"1000 D=350: F=392: GOSUB 191: F=370: GOSUB 191: F=349: GOSUB 191\n"
"1010 D=40: FOR I=1 TO 8: F=330: GOSUB 191: F=311: GOSUB 191: NEXT I: RETURN\n";

static const char prog_simon[] PROGMEM =
"10 CLS: DIM S(100): DIM F(4): DIM X(4): DIM Y(4)\n"
"20 FOR I=0 TO 3: READ F(I),X(I),Y(I): NEXT I\n"
"30 DATA 392,40,40,330,112,40,262,40,124,196,112,124\n"
"40 LOCATE 0,12: PRINT \"SIMON\"\n"
"50 FOR I=0 TO 3: BOX X(I),Y(I),60,60: LOCATE Y(I)/8+3,X(I)/6+4: PRINT I+1: NEXT I\n"
"60 LOCATE 26,1: PRINT \"WATCH, THEN PRESS 1-4\"\n"
"70 L=0: RSEED MILLIS()\n"
"80 S(L)=RND(4): L=L+1: D=450-L*15: IF D<150 THEN D=150\n"
"90 LOCATE 1,10: PRINT \"SCORE \";L-1;\"  \"\n"
"100 DELAY 500\n"
"110 FOR I=0 TO L-1: B=S(I): GOSUB 300: DELAY D/3: NEXT I\n"
"120 FOR I=0 TO L-1\n"
"130 K=INKEY(): IF K<49 OR K>52 THEN 130\n"
"140 B=K-49: GOSUB 300\n"
"150 IF B<>S(I) THEN 200\n"
"160 NEXT I\n"
"170 IF L<100 THEN 80\n"
"200 LOCATE 26,1: PRINT \"WRONG! SCORE \";L-1;\"         \"\n"
"210 TONEW 150,250: TONEW 110,600\n"
"220 LOCATE 27,1: PRINT \"ANY KEY TO PLAY AGAIN\"\n"
"230 K=INKEY(): IF K=0 THEN 230\n"
"240 RUN\n"
"300 ' light button B and play its note\n"
"310 FOR J=3 TO 29: BOX X(B)+J,Y(B)+J,60-J*2,60-J*2,2: NEXT J\n"
"320 TONEW F(B),D\n"
"330 FOR J=3 TO 29: BOX X(B)+J,Y(B)+J,60-J*2,60-J*2,2: NEXT J\n"
"340 RETURN\n";

static const char prog_jukebox[] PROGMEM =
"10 CLS: LOCATE 0,11: PRINT \"JUKEBOX\"\n"
"20 LOCATE 3,2: PRINT \"1 IN THE HALL OF THE\"\n"
"30 LOCATE 4,4: PRINT \"MOUNTAIN KING   GRIEG\"\n"
"40 LOCATE 6,2: PRINT \"2 THE ENTERTAINER  JOPLIN\"\n"
"50 LOCATE 8,2: PRINT \"3 GREENSLEEVES   TRADITIONAL\"\n"
"60 LOCATE 11,2: PRINT \"PRESS 1-3       ESC STOPS\"\n"
"70 K=INKEY(): IF K<49 OR K>51 THEN 70\n"
"80 N=K-48: GOSUB 400: READ T,R\n"
"90 FOR P=1 TO R: GOSUB 400: READ A,B: X=0: CLS\n"
"100 LOCATE 0,1: PRINT \"PLAYING \";N;\"  PART \";P;\" OF \";R\n"
"110 READ F,L: IF F=0 THEN 200\n"
"120 IF N=1 AND P>3 THEN F=F*2\n"
"130 Y=200-F/6: W=L*5: IF X+W>207 THEN X=0: CLS\n"
"140 BOX X,Y,W-1,3: LINE X,Y+1,X+W-2,Y+1\n"
"150 TONEW F,L*T-L*T/8: DELAY L*T/8: X=X+W: GOTO 110\n"
"200 IF N=1 THEN T=T*5/6\n"
"210 NEXT P: GOTO 10\n"
"400 ' find tune N\n"
"410 RESTORE: C=N\n"
"420 IF C=1 THEN RETURN\n"
"430 READ F,L: IF F=0 THEN C=C-1\n"
"440 GOTO 420\n"
"500 DATA 200,6,247,1,277,1,294,1,330,1,370,1,294,1,370,2,349,1,277,1\n"
"510 DATA 349,2,330,1,262,1,330,2,247,1,277,1,294,1,330,1,370,1,294,1\n"
"520 DATA 370,1,494,1,440,1,370,1,294,1,370,1,440,4,0,0\n"
"530 DATA 110,2,294,1,311,1,330,1,523,2,330,1,523,2,330,1,523,6,523,1\n"
"540 DATA 587,1,622,1,659,1,523,1,587,1,659,2,494,1,587,2,523,6,294,1\n"
"550 DATA 311,1,330,1,523,2,330,1,523,2,330,1,523,6,440,1,392,1,370,1\n"
"560 DATA 440,1,523,1,659,2,587,1,523,1,440,1,587,6,0,0\n"
"570 DATA 180,2,440,2,523,4,587,2,659,3,698,1,659,2,587,4,494,2,392,3\n"
"580 DATA 440,1,494,2,523,4,440,2,440,3,415,1,440,2,494,4,415,2,330,4\n"
"590 DATA 440,2,523,4,587,2,659,3,698,1,659,2,587,4,494,2,392,3,440,1\n"
"600 DATA 494,2,523,3,494,1,440,2,415,3,370,1,415,2,440,6,0,0\n";

static const char prog_musicbox[] PROGMEM =
"10 CLS: DIM F(10): FOR I=0 TO 9: READ F(I): NEXT I\n"
"20 DATA 262,294,330,392,440,523,587,659,784,880\n"
"30 RSEED MILLIS(): P=5: B=0\n"
"40 IF B%32=0 THEN CLS: LOCATE 0,6: PRINT \"THE MUSIC MACHINE\": LOCATE 27,4: PRINT \"MAKING UP A TUNE.  ESC STOPS\"\n"
"50 D=180: IF RND(5)=0 THEN D=360\n"
"60 P=P+RND(5)-2: IF P<0 THEN P=1\n"
"70 IF P>9 THEN P=8\n"
"80 IF B%8=7 THEN D=540: P=5: IF RND(2)=0 THEN P=0\n"
"90 X=(B%32)*6+10: Y=190-P*15\n"
"100 IF B%32>0 THEN LINE U,V,X,Y\n"
"110 CIRCLE X,Y,D/90: U=X: V=Y\n"
"120 TONEW F(P),D-30: DELAY 30\n"
"130 B=B+1: GOTO 40\n";
#endif

#ifdef ENABLE_TONES
#define NUM_DEMOS 13
#else
#define NUM_DEMOS 7
#endif

static const char * const demo_names[NUM_DEMOS] PROGMEM = {
  demo0_name, demo1_name, demo2_name, demo3_name, demo4_name, demo5_name, demo6_name
#ifdef ENABLE_TONES
  , demo7_name, demo8_name, demo9_name, demo10_name, demo11_name, demo12_name
#endif
};
static const char * const demo_progs[NUM_DEMOS] PROGMEM = {
  prog_lander, prog_bounce, prog_circles, prog_lines, prog_sierpinski, prog_invaders, prog_gol
#ifdef ENABLE_TONES
  , prog_ode, prog_piano, prog_soundfx, prog_simon, prog_jukebox, prog_musicbox
#endif
};

// -----------------------------------------------------------------------------

////////////////////////////////////////////////////////////////////////////////
// ASCII Characters
#define CR    '\r'
#define NL    '\n'
#define TAB   '\t'
#define BELL  '\a'
#define SPACE ' '
#define KEY_ESC 0x1B // ESC key — break/interrupt signal
#define KEY_UP  PS2_UPARROW // 0x0B — recall last input line
#define CTRLH   0x08
#define KEY_RIGHT 0x1C       // kb_read() codes for the arrows (same as MSX BASIC);
#define KEY_LEFT  0x1D       // the library's own code for left is the same as CTRLH

typedef short unsigned LINENUM;

static unsigned char program[kRamSize];
static unsigned char *txtpos,*list_line;
static unsigned char expression_error;
static unsigned char *tempsp;
// Keys typed while a program runs wait here, so none are lost while it is busy.
// The ESC check (breakcheck) moves keys from the keyboard into this queue;
// INKEY() and the line editor take them out. ESC itself sets esc_pending.
#define KQ_SIZE 8
static uint8_t kq[KQ_SIZE], kq_head = 0, kq_count = 0;
static bool esc_pending = false;

#define HISTORY_LEN 80
static char    history_buf[HISTORY_LEN];
static uint8_t history_len = 0;

// Longest line getln() accepts. Stored lines carry a one-byte length that also
// covers the 4 bytes of header + NL, so this must stay below 252.
#define LINE_MAX_LEN 250
// Free bytes a new line, DIM or SDEF must leave behind, so there is always room
// to type a command (NEW, ESAVE...) at the prompt.
#define MIN_FREE     48
static unsigned char *input_buf;          // where INPUT may collect text (after any direct-mode line)
static bool load_overflow = false;        // a line did not fit while loading

static uint8_t g_cur_x = 0, g_cur_y = 0;
static void shadow_advance(uint8_t c);

// ---- Persistent user settings ----
// Stored in the top SETTINGS_SIZE bytes of internal EEPROM (always internal,
// regardless of whether programs use the external SPI EEPROM).
// FORMAT stops before SETTINGS_ADDR so these survive a program format.
struct settings_t {
    uint8_t font;    // 0..3: font4x6, font6x8, font8x8, 8x8ext
    uint8_t blink;   // 0..3: 250ms, 500ms, 1000ms, off
    uint8_t cursor;  // 0..2: underscore, block, bar
    uint8_t flags;   // bit0=autorun on boot, bit1=beep on boot, bit2=logo screen on boot
    uint8_t h_start; // TVout force_outstart value (µs); default 12
    uint8_t v_start; // TVout force_linestart value (scanline); default 44
};
#define SETTINGS_FLAG_AUTORUN   0x01
#define SETTINGS_FLAG_BOOT_BEEP 0x02
#define SETTINGS_FLAG_LOGO      0x04

#define SETTINGS_MAGIC 0xBD              // bumped from 0xBC — cursor field added
#define SETTINGS_SIZE  7                 // 1 byte magic + 6 bytes data
#define SETTINGS_ADDR  (E2END - SETTINGS_SIZE + 1)

// Default h_start/v_start: honour compile-time overrides if present, else TVout PAL defaults.
#ifdef DISPLAY_H_START_US
  #define SETTINGS_DEFAULT_H DISPLAY_H_START_US
#else
  #define SETTINGS_DEFAULT_H 12
#endif
#ifdef DISPLAY_V_START_LINE
  #define SETTINGS_DEFAULT_V DISPLAY_V_START_LINE
#else
  #define SETTINGS_DEFAULT_V 44
#endif

static settings_t g_settings = { 1, 1, 0, 0, SETTINGS_DEFAULT_H, SETTINGS_DEFAULT_V };

#ifdef ENABLE_EEPROM
static void settings_load() {
    if (EEPROM.read(SETTINGS_ADDR) != SETTINGS_MAGIC) return;
    uint8_t f = EEPROM.read(SETTINGS_ADDR + 1);
    uint8_t b = EEPROM.read(SETTINGS_ADDR + 2);
    uint8_t c = EEPROM.read(SETTINGS_ADDR + 3);
    uint8_t fl= EEPROM.read(SETTINGS_ADDR + 4);
    uint8_t h = EEPROM.read(SETTINGS_ADDR + 5);
    uint8_t v = EEPROM.read(SETTINGS_ADDR + 6);
    g_settings.font    = (f  < 4)  ? f  : 1;
    g_settings.blink   = (b  < 4)  ? b  : 1;
    g_settings.cursor  = (c  < 3)  ? c  : 0;
    g_settings.flags   = fl & (SETTINGS_FLAG_AUTORUN | SETTINGS_FLAG_BOOT_BEEP | SETTINGS_FLAG_LOGO);
    g_settings.h_start = (h  >= 8 && h  <= 20) ? h  : SETTINGS_DEFAULT_H;
    g_settings.v_start = (v  >= 10 && v <= 80)  ? v  : SETTINGS_DEFAULT_V;
}
static void settings_save() {
    EEPROM.update(SETTINGS_ADDR,     SETTINGS_MAGIC);
    EEPROM.update(SETTINGS_ADDR + 1, g_settings.font);
    EEPROM.update(SETTINGS_ADDR + 2, g_settings.blink);
    EEPROM.update(SETTINGS_ADDR + 3, g_settings.cursor);
    EEPROM.update(SETTINGS_ADDR + 4, g_settings.flags);
    EEPROM.update(SETTINGS_ADDR + 5, g_settings.h_start);
    EEPROM.update(SETTINGS_ADDR + 6, g_settings.v_start);
}
#else
static void settings_load() {}
static void settings_save() {}
#endif

static void settings_apply() {
    g_font_ptr = font_table[g_settings.font];
    g_font_w   = font_w_table[g_settings.font];
    g_font_h   = font_h_table[g_settings.font];
    TV.select_font(g_font_ptr);
    TV.force_outstart(g_settings.h_start);
    TV.force_linestart(g_settings.v_start);
}

/***********************************************************/
// Keyword table and constants - the last character has 0x80 added to it
static const unsigned char keywords[] PROGMEM = {
  'L','I','S','T'+0x80,
  'L','O','A','D'+0x80,
  'N','E','W'+0x80,
  'R','U','N'+0x80,
  'S','A','V','E'+0x80,
  'N','E','X','T'+0x80,
  'L','E','T'+0x80,
  'I','F'+0x80,
  'G','O','T','O'+0x80,
  'G','O','S','U','B'+0x80,
  'R','E','T','U','R','N'+0x80,
  'R','E','M'+0x80,
  'F','O','R'+0x80,
  'I','N','P','U','T'+0x80,
  'P','R','I','N','T'+0x80,
  'P','O','K','E'+0x80,
  'S','T','O','P'+0x80,
  'B','Y','E'+0x80,
  'F','I','L','E','S'+0x80,
  'M','E','M'+0x80,
  '?'+ 0x80,
  '\''+ 0x80,
  'A','W','R','I','T','E'+0x80,
  'D','W','R','I','T','E'+0x80,
  'D','E','L','A','Y'+0x80,
  'E','N','D'+0x80,
  'R','S','E','E','D'+0x80,
  'C','H','A','I','N'+0x80,
  'D','A','T','A'+0x80,
  'R','E','A','D'+0x80,
  'R','E','S','T','O','R','E'+0x80,
#ifdef ENABLE_TONES
  'T','O','N','E','W'+0x80,
  'T','O','N','E'+0x80,
  'N','O','T','O','N','E'+0x80,
#endif
#ifdef ENABLE_EEPROM
  'E','C','H','A','I','N'+0x80,
  'E','L','I','S','T'+0x80,
  'E','L','O','A','D'+0x80,
  'E','F','O','R','M','A','T'+0x80,
  'E','S','A','V','E'+0x80,
  'E','P','A','R','T','I','T','I','O','N'+0x80,
  'E','W','R','I','T','E'+0x80,
  'E','R','E','A','D'+0x80,
#endif
  'E','L','S','E'+0x80,
  'C','L','S'+0x80,
  'L','O','C','A','T','E'+0x80,
  'P','I','X','E','L'+0x80,
  'L','I','N','E'+0x80,
  'B','O','X'+0x80,
  'C','I','R','C','L','E'+0x80,
  'O','N'+0x80,
  'W','H','I','L','E'+0x80,
  'W','E','N','D'+0x80,
  'D','I','M'+0x80,
  'P','L','O','T'+0x80,
  'S','D','E','F'+0x80,
  'S','P','R','I','T','E'+0x80,
  'S','E','D','I','T'+0x80,
  'S','E','T','T','I','N','G','S'+0x80,
  'D','E','M','O','S'+0x80,
  'D','U','M','P'+0x80,
  'H','E','L','P'+0x80,
  'E','D','I','T'+0x80,
  'W','O','R','D','P','R','O'+0x80,
  'S','H','E','E','T'+0x80,
  0
};

enum {
  KW_LIST = 0,
  KW_LOAD, KW_NEW, KW_RUN, KW_SAVE,
  KW_NEXT, KW_LET, KW_IF,
  KW_GOTO, KW_GOSUB, KW_RETURN,
  KW_REM,
  KW_FOR,
  KW_INPUT, KW_PRINT,
  KW_POKE,
  KW_STOP, KW_BYE,
  KW_FILES,
  KW_MEM,
  KW_QMARK, KW_QUOTE,
  KW_AWRITE, KW_DWRITE,
  KW_DELAY,
  KW_END,
  KW_RSEED,
  KW_CHAIN,
  KW_DATA, KW_READ, KW_RESTORE,
#ifdef ENABLE_TONES
  KW_TONEW, KW_TONE, KW_NOTONE,
#endif
#ifdef ENABLE_EEPROM
  KW_ECHAIN, KW_ELIST, KW_ELOAD, KW_EFORMAT, KW_ESAVE, KW_EPARTITION, KW_EWRITE, KW_EREAD,
#endif
  KW_ELSE,
  KW_CLS, KW_LOCATE,
  KW_PIXEL, KW_LINE, KW_BOX, KW_CIRCLE,
  KW_ON,
  KW_WHILE, KW_WEND,
  KW_DIM,
  KW_PLOT,
  KW_SDEF,
  KW_SPRITE,
  KW_SEDIT,
  KW_SETTINGS,
  KW_DEMOS,
  KW_DUMP,
  KW_HELP,
  KW_EDIT,
  KW_WORDPRO, KW_SHEET,
  KW_DEFAULT /* always the final one*/
};

struct stack_for_frame {
  char frame_type;
  char for_var;
  short int terminal;
  short int step;
  unsigned char *current_line;
  unsigned char *txtpos;
};

struct stack_gosub_frame {
  char frame_type;
  unsigned char *current_line;
  unsigned char *txtpos;
};

struct stack_while_frame {
  char frame_type;
  unsigned char *current_line; // line containing WHILE
  unsigned char *txtpos;       // points at condition expression (after WHILE keyword)
};

// Quarter-wave SIN table: sin(d°)*100 for d = 0..90
// Scale of 100 keeps values intuitive: SIN(90)=100, SIN(45)=71.
// Use as: X = X0 + SIN(A) * R / 100
static const int8_t sin_table[] PROGMEM = {
    0,  2,  3,  5,  7,  9, 10, 12, 14, 16,  //  0- 9
   17, 19, 21, 22, 24, 26, 28, 29, 31, 33,  // 10-19
   34, 36, 37, 39, 41, 42, 44, 45, 47, 48,  // 20-29
   50, 52, 53, 54, 56, 57, 59, 60, 62, 63,  // 30-39
   64, 66, 67, 68, 69, 71, 72, 73, 74, 75,  // 40-49
   77, 78, 79, 80, 81, 82, 83, 84, 85, 86,  // 50-59
   87, 87, 88, 89, 90, 91, 91, 92, 93, 93,  // 60-69
   94, 95, 95, 96, 96, 97, 97, 97, 98, 98,  // 70-79
   98, 99, 99, 99, 99,100,100,100,100,100,  // 80-89
  100                                        // 90
};

static const unsigned char func_tab[] PROGMEM = {
  'P','E','E','K'+0x80,
  'A','B','S'+0x80,
  'A','R','E','A','D'+0x80,
  'D','R','E','A','D'+0x80,
  'R','N','D'+0x80,
  'S','Q','R'+0x80,
  'S','G','N'+0x80,
  'I','N','K','E','Y'+0x80,
  'M','I','L','L','I','S'+0x80,
  'C','H','R'+0x80,
  'S','C','R','W'+0x80,
  'S','C','R','H'+0x80,
  'S','I','N'+0x80,
  'C','O','S'+0x80,
  'L','E','N'+0x80,
  'A','S','C'+0x80,
  'V','A','L'+0x80,
#ifdef ENABLE_EEPROM
  'E','S','L','O','T'+0x80,
  'E','S','I','Z','E'+0x80,
  'E','L','E','N'+0x80,
#endif
  0
};
#define FUNC_PEEK    0
#define FUNC_ABS     1
#define FUNC_AREAD   2
#define FUNC_DREAD   3
#define FUNC_RND     4
#define FUNC_SQR     5
#define FUNC_SGN     6
#define FUNC_INKEY   7
#define FUNC_MILLIS  8
#define FUNC_CHR     9
#define FUNC_SCRW    10
#define FUNC_SCRH    11
#define FUNC_SIN     12
#define FUNC_COS     13
#define FUNC_LEN     14
#define FUNC_ASC     15
#define FUNC_VAL     16
#ifdef ENABLE_EEPROM
#define FUNC_ESLOT   17
#define FUNC_ESIZE   18
#define FUNC_ELEN    19
#define FUNC_UNKNOWN 20
#else
#define FUNC_UNKNOWN 17
#endif

// Functions that return a string
static const unsigned char strfunc_tab[] PROGMEM = {
  'L','E','F','T','$'+0x80,
  'R','I','G','H','T','$'+0x80,
  'M','I','D','$'+0x80,
  'C','H','R','$'+0x80,
  'S','T','R','$'+0x80,
  0
};
#define STRFUNC_LEFT    0
#define STRFUNC_RIGHT   1
#define STRFUNC_MID     2
#define STRFUNC_CHR     3
#define STRFUNC_STR     4
#define STRFUNC_UNKNOWN 5

static const unsigned char to_tab[] PROGMEM = {
  'T','O'+0x80,
  0
};

static const unsigned char step_tab[] PROGMEM = {
  'S','T','E','P'+0x80,
  0
};

static const unsigned char relop_tab[] PROGMEM = {
  '>','='+0x80,
  '<','>'+0x80,
  '>'+0x80,
  '='+0x80,
  '<','='+0x80,
  '<'+0x80,
  '!','='+0x80,
  0
};

#define RELOP_GE		0
#define RELOP_NE		1
#define RELOP_GT		2
#define RELOP_EQ		3
#define RELOP_LE		4
#define RELOP_LT		5
#define RELOP_NE_BANG		6
#define RELOP_UNKNOWN	7

static const unsigned char logop_tab[] PROGMEM = {
  'A','N','D'+0x80,
  'O','R'+0x80,
  0
};
#define LOGOP_AND     0
#define LOGOP_OR      1
#define LOGOP_UNKNOWN 2

static const unsigned char highlow_tab[] PROGMEM = {
  'H','I','G','H'+0x80,
  'H','I'+0x80,
  'L','O','W'+0x80,
  'L','O'+0x80,
  0
};
#define HIGHLOW_HIGH    1
#define HIGHLOW_UNKNOWN 4

static const unsigned char then_tab[] PROGMEM = {
  'T','H','E','N'+0x80,
  0
};

// ---- Tokens ----------------------------------------------------------------
// When a line is typed (or loaded), each keyword is replaced by one byte of 0x80
// or more, as on a C64 or BBC Micro: PRINT takes 1 byte instead of 5, so
// programs take about a third less memory. LIST, EDIT and SAVE spell the
// keywords out again, so saved programs stay plain text.
// Each table's words get a run of token numbers, in the order of tok_tables.
// Relational operators are only 1 or 2 characters, so they stay as text; so do
// ? and ' (scantable still matches text, for these and for INPUT and DATA).
#define TOK_KW    0x80
#define TOK_FUNC  (TOK_KW + KW_DEFAULT)
#define TOK_STRF  (TOK_FUNC + FUNC_UNKNOWN)
#define TOK_TO    (TOK_STRF + STRFUNC_UNKNOWN)
#define TOK_STEP  (TOK_TO + 1)
#define TOK_LOGOP (TOK_STEP + 1)
#define TOK_HL    (TOK_LOGOP + LOGOP_UNKNOWN)
#define TOK_THEN  (TOK_HL + HIGHLOW_UNKNOWN)
#define TOK_END   (TOK_THEN + 1)      // first number that isn't a token
#define TOK_TABLES 8
#if TOK_END > 0x100
#error too many keywords to give each a one-byte token
#endif
#define TOK_ELSE  (TOK_KW + KW_ELSE)
#define TOK_REM   (TOK_KW + KW_REM)
#define TOK_DATA  (TOK_KW + KW_DATA)
#define TOK_WHILE (TOK_KW + KW_WHILE)
#define TOK_WEND  (TOK_KW + KW_WEND)

static const unsigned char * const tok_tables[TOK_TABLES] PROGMEM = {
  keywords, func_tab, strfunc_tab, to_tab, step_tab, logop_tab, highlow_tab, then_tab
};
static const uint8_t tok_base[TOK_TABLES + 1] PROGMEM = {
  TOK_KW, TOK_FUNC, TOK_STRF, TOK_TO, TOK_STEP, TOK_LOGOP, TOK_HL, TOK_THEN, TOK_END
};

static bool is_token(unsigned char c) { return c >= TOK_KW && c < TOK_END; }

// The spelling of token t in PROGMEM, its last letter with 0x80 added.
static const unsigned char *tok_name(uint8_t t)
{
  uint8_t i = 0;
  while(t >= pgm_read_byte(&tok_base[i + 1])) i++;
  const unsigned char *p = (const unsigned char *)pgm_read_ptr(&tok_tables[i]);
  for(t -= pgm_read_byte(&tok_base[i]); t; t--)
    while(!(pgm_read_byte(p++) & 0x80));
  return p;
}

// Replace the keywords in the upper-cased line at p (up to NL) with tokens, in
// place. The longest word wins (TONE, not TO). Strings stay as typed, and so
// does the rest of the line after REM or DATA.
static void crunch(unsigned char *p)
{
  unsigned char *d = p, *start = p;
  while(*p != NL) {
    unsigned char c = *p;
    if(c == '"' || c == '\'') {                 // a string: copy it as it is
      *d++ = *p++;
      while(*p != NL && *p != c) *d++ = *p++;
      if(*p == c) *d++ = *p++;
      continue;
    }
    if(c == '$' && (d == start || d[-1] < 'A' || d[-1] > 'Z')) {   // hex number, not A$
      *d++ = *p++;
      while((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'F')) *d++ = *p++;
      continue;
    }
    if(c < 'A' || c > 'Z') { *d++ = *p++; continue; }

    uint8_t best = 0, best_len = 0;
    for(uint8_t i = 0; i < TOK_TABLES; i++) {
      const unsigned char *w = (const unsigned char *)pgm_read_ptr(&tok_tables[i]);
      uint8_t t = pgm_read_byte(&tok_base[i]);
      while(pgm_read_byte(w)) {
        uint8_t n = 0, k;
        while(1) {
          k = pgm_read_byte(w++);
          if(p[n] != (k & 0x7F)) break;
          n++;
          if(k & 0x80) {
            if(n > best_len) { best = t; best_len = n; }
            break;
          }
        }
        while(!(k & 0x80)) k = pgm_read_byte(w++);   // to the next word
        t++;
      }
    }
    if(best_len < 2) { *d++ = *p++; continue; }   // a variable (or ? and ')
    *d++ = best;
    p += best_len;
    if(best == TOK_REM || best == TOK_DATA)
      while(*p != NL) *d++ = *p++;
  }
  *d = NL;
}

static void outchar(unsigned char c);

// The text of the stored line at p (up to NL), with its keywords spelled out.
// mode 0 only counts; 1 prints it, with ^ in front of mark; 2 copies it to dst.
// Returns the number of characters.
static uint16_t untoken(const unsigned char *p, uint8_t mode, unsigned char *dst, const unsigned char *mark)
{
  uint16_t n = 0;
  unsigned char q = 0;       // inside a string: the quote it started with
  bool raw = false;          // after REM or DATA
  for(; *p != NL; p++) {
    if(mode == 1 && p == mark) outchar('^');
    unsigned char c = *p;
    if(!q && !raw && is_token(c)) {
      if(c == TOK_REM || c == TOK_DATA) raw = true;
      const unsigned char *w = tok_name(c);
      do {
        c = pgm_read_byte(w++);
        if(mode == 1) outchar(c & 0x7F);
        else if(mode == 2) *dst++ = c & 0x7F;
        n++;
      } while(!(c & 0x80));
      continue;
    }
    if(!raw) {
      if(q) { if(c == q) q = 0; }
      else if(c == '"' || c == '\'') q = c;
    }
    if(mode == 1) outchar(c);
    else if(mode == 2) *dst++ = c;
    n++;
  }
  if(mode == 1 && p == mark) outchar('^');
  return n;
}

#define STACK_SIZE (sizeof(struct stack_for_frame)*5)
#define VAR_SIZE   sizeof(short int)  // size of numeric variables
#define STRING_SIZE 33                // 32 usable chars + null terminator

static unsigned char *stack_limit;
static unsigned char *program_start;
static unsigned char *program_end;
static unsigned char *stack; // Software stack for things that should go on the CPU stack
static unsigned char *variables_begin;
static unsigned char *string_begin;   // 26 string vars A$..Z$, each STRING_SIZE bytes
static unsigned char *current_line;
static unsigned char *sp1;

// Integer array support: data carved downward from variables_begin.
// arrays_top starts at variables_begin and moves down as arrays are DIMmed.
// Free BASIC memory = arrays_top - program_end.
#define MAX_ARRAYS 8
struct array_entry_t {
  unsigned char  name;   // 'A'..'Z'
  uint16_t       size;   // element count (as many as fit in memory)
  unsigned char *data;   // pointer into program[] below variables_begin
};
static struct array_entry_t array_tab[MAX_ARRAYS];
static uint8_t              num_arrays;
static unsigned char       *arrays_top;

// Sprite support: data carved downward from arrays_top.
#define MAX_SPRITES 16
#define SPRITE_SIZE 8
struct sprite_entry_t {
  unsigned char  id;
  unsigned char *data;
};
static struct sprite_entry_t sprite_tab[MAX_SPRITES];
static uint8_t               num_sprites;

#define STACK_GOSUB_FLAG  'G'
#define STACK_FOR_FLAG    'F'
#define STACK_WHILE_FLAG  'W'
static unsigned char table_index;
static LINENUM linenum;

static const unsigned char okmsg[]            PROGMEM = "READY.";
static const unsigned char memorymsg[]        PROGMEM = " bytes free";
static const unsigned char linesloadedmsg[]   PROGMEM = " LINES LOADED";
#ifdef ENABLE_EEPROM
static const unsigned char ee_bytesMsg[]  PROGMEM = " EEPROM BYTES";
static const unsigned char ee_slotsMsg[]  PROGMEM = " SLOTS (";
static const unsigned char ee_eachMsg[]   PROGMEM = " BYTES EACH)";
static const unsigned char ee_emptyMsg[]  PROGMEM = "EMPTY";
static const unsigned char ee_usedMsg[]   PROGMEM = " SLOTS USED";
static const unsigned char ee_bytesMsg2[] PROGMEM = " BYTES";
static const unsigned char ee_dataMsg[]   PROGMEM = " DATA";
#endif
static const unsigned char breakmsg[]         PROGMEM = "BREAK";
static const unsigned char tryagainmsg[]      PROGMEM = ". TRY AGAIN.";
static const unsigned char inmsg[]            PROGMEM = " IN ";
static const unsigned char indentmsg[]        PROGMEM = "    ";
static const unsigned char dirextmsg[]        PROGMEM = "(dir)";
static const unsigned char slashmsg[]         PROGMEM = "/";
static const unsigned char spacemsg[]         PROGMEM = " ";
static const unsigned char kbdmsg[]           PROGMEM = "Keyboard: ";
static const unsigned char kbdFound[]         PROGMEM = "FOUND";
static const unsigned char kbdNotFound[]      PROGMEM = "NOT FOUND";

static void boot_splash(void);

static int inchar(void);
static int kb_read(void);
static void outchar(unsigned char c);
static void line_terminator(void);
void printmsgNoNL(const unsigned char *msg);
static short int expr_relop(void);
static short int expression(void);
static unsigned char breakcheck(void);
static bool wait_ms(uint16_t ms);
// ---- Errors ----------------------------------------------------------------
// expression_error holds the code of the first error in the current statement,
// 0 if there is none. err_msgs must be in the same order as the enum.
enum {
  ERR_SYNTAX = 1,
  ERR_COMMAND,
  ERR_FUNCTION,
  ERR_NUMBER,
  ERR_STRING,   // the last one that shows the line with a marker
  ERR_DIV0,
  ERR_VALUE,
  ERR_BIG,
  ERR_NOLINE,
  ERR_LINENO,
  ERR_MEMORY,
  ERR_NEST,
  ERR_NEXT,
  ERR_RETURN,
  ERR_WHILE,
  ERR_WEND,
  ERR_NODATA,
  ERR_BADDATA,
  ERR_NODIM,
  ERR_INDEX,
  ERR_REDIM,
  ERR_ARRAYS,
  ERR_SPRITES,
  ERR_SPRITE,
  ERR_SLOT,
  ERR_EMPTY,
  ERR_TOOBIG,
  ERR_NAME,
  ERR_FILE,
  ERR_WRITE,
  ERR_CARD,
  ERR_FEATURE,
  ERR_ISDATA,
  ERR_MISMATCH,
};
static const char err_msgs[] PROGMEM =
  "SYNTAX ERROR\0"
  "UNKNOWN COMMAND\0"
  "UNKNOWN FUNCTION\0"
  "NUMBER EXPECTED\0"
  "STRING EXPECTED\0"
  "DIVISION BY ZERO\0"
  "VALUE OUT OF RANGE\0"
  "NUMBER TOO BIG\0"
  "LINE NOT FOUND\0"
  "BAD LINE NUMBER\0"
  "OUT OF MEMORY\0"
  "NESTED TOO DEEP\0"
  "NEXT WITHOUT FOR\0"
  "RETURN WITHOUT GOSUB\0"
  "WHILE WITHOUT WEND\0"
  "WEND WITHOUT WHILE\0"
  "OUT OF DATA\0"
  "BAD DATA\0"
  "ARRAY NOT DIMENSIONED\0"
  "INDEX OUT OF RANGE\0"
  "ARRAY ALREADY DIMENSIONED\0"
  "TOO MANY ARRAYS\0"
  "TOO MANY SPRITES\0"
  "SPRITE NOT DEFINED\0"
  "NO SUCH SLOT\0"
  "SLOT IS EMPTY\0"
  "TOO BIG FOR SLOT\0"
  "BAD FILE NAME\0"
  "FILE NOT FOUND\0"
  "CANNOT WRITE FILE\0"
  "SD CARD NOT READY\0"
  "NOT AVAILABLE\0"
  "SLOT HOLDS DATA\0"
  "DATA DOES NOT MATCH\0";
static unsigned char *err_pos;   // where in the text the error was found

// Record an error. The first one wins, as later ones are usually a consequence.
static void fail(unsigned char code)
{
  if(expression_error) return;
  expression_error = code;
  err_pos = txtpos;
}

// For use in loop(): record an error, stop the program and print the message.
#define FAIL(code) do { fail(code); goto report; } while(0)

static void print_error(void)
{
  const char *m = err_msgs;
  for(uint8_t i = 1; i < expression_error; i++)
    m += strlen_P(m) + 1;
  printmsgNoNL((const unsigned char *)m);
}

/***************************************************************************/
static void ignore_blanks(void)
{
  while(*txtpos == SPACE || *txtpos == TAB)
    txtpos++;
}

static bool at_eol(void)
{
  ignore_blanks();
  return *txtpos == NL || *txtpos == ':' || *txtpos == TOK_ELSE;
}

// Return pointer to array element name[idx], or NULL with the error set.
static short int *array_ptr(unsigned char name, short int idx)
{
  for(uint8_t i = 0; i < num_arrays; i++) {
    if(array_tab[i].name == name) {
      if(idx < 0 || idx >= (short int)array_tab[i].size) { fail(ERR_INDEX); return NULL; }
      return ((short int *)array_tab[i].data) + idx;
    }
  }
  fail(ERR_NODIM);
  return NULL;
}


/***************************************************************************/
static void scantable(const unsigned char *table)
{
  int i = 0;
  table_index = 0;
  ignore_blanks();
  if(is_token(*txtpos)) {
    for(uint8_t t = 0; t < TOK_TABLES; t++) {
      if((const unsigned char *)pgm_read_ptr(&tok_tables[t]) != table) continue;
      uint8_t lo = pgm_read_byte(&tok_base[t]), hi = pgm_read_byte(&tok_base[t + 1]);
      if(*txtpos >= lo && *txtpos < hi) {
        table_index = *txtpos - lo;
        txtpos++;
        ignore_blanks();
      } else
        table_index = hi - lo;   // a token, but not one of this table's
      return;
    }
  }
  // Text: the relational operators, ? and ', and what INPUT and READ parse
  while(1)
  {
    // Run out of table entries?
    if(pgm_read_byte( table ) == 0)
      return;

    // Do we match this character?
    if(txtpos[i] == pgm_read_byte( table ))
    {
      i++;
      table++;
    }
    else
    {
      // do we match the last character of keywork (with 0x80 added)? If so, return
      if(txtpos[i]+0x80 == pgm_read_byte( table ))
      {
        txtpos += i+1;  // Advance the pointer to following the keyword
        ignore_blanks();
        return;
      }

      // Forward to the end of this keyword
      while((pgm_read_byte( table ) & 0x80) == 0)
        table++;

      // Now move on to the first character of the next word, and reset the position index
      table++;
      table_index++;
      ignore_blanks();
      i = 0;
    }
  }
}

/***************************************************************************/
void printUnum(unsigned long num);

void printnum(int num)
{
  if(num < 0) {
    outchar('-');
    printUnum(-(long)num);  // long: -(-32768) does not fit in an int
  } else
    printUnum(num);
}

void printUnum(unsigned long num)
{
  char buf[11]; // "4294967295\0"
  int i = 10;
  buf[i] = '\0';

  do {
    buf[--i] = '0' + num % 10;
    num /= 10;
  } while(num > 0);

  while(buf[i]) outchar(buf[i++]);
}

static void printHex2(unsigned char v) {
  uint8_t h = v >> 4;
  outchar(h  < 10 ? '0' + h  : 'A' + h  - 10);
  h = v & 0xF;
  outchar(h  < 10 ? '0' + h  : 'A' + h  - 10);
}

static void printHex4(unsigned int v) {
  printHex2((unsigned char)(v >> 8));
  printHex2((unsigned char)(v & 0xFF));
}

/***************************************************************************/
static unsigned short testnum(void)
{
  unsigned short num = 0;
  ignore_blanks();

  while(*txtpos>= '0' && *txtpos <= '9' )
  {
    // Trap overflows
    if(num > 6553 || (num == 6553 && *txtpos > '4'))  // 65535 is the error marker
    {
      num = 0xFFFF;
      break;
    }

    num = num *10 + *txtpos - '0';
    txtpos++;
  }
  return	num;
}

/***************************************************************************/
static unsigned char print_quoted_string(void)
{
  int i=0;
  unsigned char delim = *txtpos;
  if(delim != '"' && delim != '\'')
    return 0;
  txtpos++;

  // Check we have a closing delimiter
  while(txtpos[i] != delim)
  {
    if(txtpos[i] == NL)
      return 0;
    i++;
  }

  // Print the characters
  while(*txtpos != delim)
  {
    outchar(*txtpos);
    txtpos++;
  }
  txtpos++; // Skip over the last delimiter

  return 1;
}


/***************************************************************************/
void printmsgNoNL(const unsigned char *msg)
{
  while( pgm_read_byte( msg ) != 0 ) {
    outchar( pgm_read_byte( msg++ ) );
  };
}

/***************************************************************************/
void printmsg(const unsigned char *msg)
{
  printmsgNoNL(msg);
  line_terminator();
}

static short int sin_deg(short int d) {
    d = d % 360; if(d < 0) d += 360;
    if(d <= 90)  return  (short int)pgm_read_byte(&sin_table[d]);
    if(d <= 180) return  (short int)pgm_read_byte(&sin_table[180 - d]);
    if(d <= 270) return -(short int)pgm_read_byte(&sin_table[d - 180]);
                 return -(short int)pgm_read_byte(&sin_table[360 - d]);
}

// Nested expressions recurse on the C stack, which is only about 2 KB here.
// The evaluators give up with an error when less than this is left.
#define STACK_RESERVE 400
#ifdef __AVR__
static int stack_free(void) {
    extern char *__brkval;   // top of the heap (the framebuffer lives there)
    char here;
    return &here - __brkval;
}
#endif

// True if a string expression starts at txtpos: a literal, A$, or LEFT$( etc.
static bool at_string(void) {
    ignore_blanks();
    if(*txtpos == '"' || *txtpos == '\'') return true;
    if(*txtpos >= TOK_STRF && *txtpos < TOK_STRF + STRFUNC_UNKNOWN) return true;
    unsigned char *p = txtpos;
    while(*p >= 'A' && *p <= 'Z') p++;
    return p != txtpos && *p == '$';
}

// Skip blanks and the expected character; false if something else is there.
static bool expect(unsigned char c) {
    ignore_blanks();
    if(*txtpos != c) return false;
    txtpos++;
    return true;
}

static bool str_expr(unsigned char *dest);

// Parse one string term into dest (STRING_SIZE bytes): a literal, a variable or
// a string function. Functions build their result in place in dest.
static bool str_term(unsigned char *dest) {
    if(!at_string()) { fail(ERR_STRING); return false; }
    if(*txtpos == '"' || *txtpos == '\'') {
        unsigned char q = *txtpos++;
        uint8_t i = 0;
        while(*txtpos != q && *txtpos != NL && i < STRING_SIZE - 1)
            dest[i++] = *txtpos++;
        dest[i] = '\0';
        while(*txtpos != q && *txtpos != NL) txtpos++;  // drop anything past 32 chars
        if(*txtpos == q) txtpos++;
        return true;
    }
    if(txtpos[1] == '$') {
        strcpy((char *)dest, (char *)(string_begin + (txtpos[0] - 'A') * STRING_SIZE));
        txtpos += 2;
        return true;
    }

    scantable(strfunc_tab);
    unsigned char f = table_index;
    if(f == STRFUNC_UNKNOWN) { fail(ERR_FUNCTION); return false; }
    if(!expect('(')) return false;

    if(f == STRFUNC_CHR || f == STRFUNC_STR) {
        short int n = expression();
        if(expression_error || !expect(')')) return false;
        if(f == STRFUNC_STR)
            itoa(n, (char *)dest, 10);
        else {
            if(n < 0 || n > 255) { fail(ERR_VALUE); return false; }
            dest[0] = n;
            dest[1] = '\0';
        }
        return true;
    }

    // LEFT$(s,n)  RIGHT$(s,n)  MID$(s,start[,n]) - start counts from 1
    if(!str_expr(dest) || !expect(',')) return false;
    short int n = expression();
    if(n < 0) fail(ERR_VALUE);
    if(expression_error) return false;
    short int len = strlen((char *)dest), from = 0;
    if(f == STRFUNC_MID) {
        if(n == 0) { fail(ERR_VALUE); return false; }
        from = n - 1;
        n = STRING_SIZE;
        ignore_blanks();
        if(*txtpos == ',') {
            txtpos++;
            n = expression();
            if(n < 0) fail(ERR_VALUE);
            if(expression_error) return false;
        }
    } else if(f == STRFUNC_RIGHT && n < len)
        from = len - n;
    if(!expect(')')) return false;
    if(from > len) from = len;
    if(n > len - from) n = len - from;
    memmove(dest, dest + from, n);
    dest[n] = '\0';
    return true;
}

// Parse a string expression, term [+ term ...], into dest (STRING_SIZE bytes).
// Advances txtpos past it. Results longer than 32 characters are cut.
static bool str_expr(unsigned char *dest) {
    if(stack_free() < STACK_RESERVE) { fail(ERR_NEST); return false; }
    if(!str_term(dest)) return false;
    ignore_blanks();
    while(*txtpos == '+') {
        unsigned char part[STRING_SIZE];
        txtpos++;
        if(!str_term(part)) return false;
        uint8_t len = strlen((char *)dest);
        strncpy((char *)dest + len, (char *)part, STRING_SIZE - 1 - len);
        dest[STRING_SIZE - 1] = '\0';
        ignore_blanks();
    }
    return true;
}

// Evaluate into a temporary first, so A$ = B$ + A$ works and an error leaves
// the variable unchanged.
static bool str_assign(unsigned char *var) {
    unsigned char tmp[STRING_SIZE];
    if(!str_expr(tmp)) return false;
    ignore_blanks();
    if(!at_eol()) return false;
    memcpy(var, tmp, STRING_SIZE);
    return true;
}

// PRINT a string expression. Terms go straight to the screen, so literals (and
// the whole result) may be longer than 32 characters.
static bool str_print(void) {
    unsigned char tmp[STRING_SIZE];
    do {
        ignore_blanks();
        if(*txtpos == '"' || *txtpos == '\'') {
            if(!print_quoted_string()) return false;
        } else {
            if(!str_term(tmp)) return false;
            for(unsigned char *s = tmp; *s; s++) outchar(*s);
        }
        ignore_blanks();
    } while(*txtpos == '+' && txtpos++);
    return true;
}

// LEN(s), ASC(s), VAL(s): the functions that turn a string into a number.
__attribute__((noinline)) static short int str_to_num(unsigned char f) {
    unsigned char tmp[STRING_SIZE];
    if(!expect('(') || !str_expr(tmp) || !expect(')')) {
        fail(ERR_SYNTAX);
        return 0;
    }
    if(f == FUNC_LEN) return strlen((char *)tmp);
    if(f == FUNC_ASC) return tmp[0];
    return atoi((char *)tmp);
}

// string relop string: 1 or 0
__attribute__((noinline)) static short int str_compare(void) {
    unsigned char a[STRING_SIZE], b[STRING_SIZE];
    if(str_expr(a)) {
        scantable(relop_tab);
        unsigned char relop = table_index;
        if(relop == RELOP_UNKNOWN)
            fail(*txtpos == NL || *txtpos == ':' ? ERR_NUMBER : ERR_SYNTAX);  // a string on its own
        else if(str_expr(b)) {
            int cmp = strcmp((char *)a, (char *)b);
            switch(relop) {
            case RELOP_EQ: return cmp == 0;
            case RELOP_LT: return cmp <  0;
            case RELOP_GT: return cmp >  0;
            case RELOP_LE: return cmp <= 0;
            case RELOP_GE: return cmp >= 0;
            default:       return cmp != 0;
            }
        }
    }
    fail(ERR_SYNTAX);
    return 0;
}

// Show or hide the cursor. It inverts the pixels it covers, so calling this a
// second time restores whatever character is underneath.
static void cursor_toggle(void) {
    uint8_t x0 = g_cur_x, x1 = g_cur_x + FONT_W - 1;
    uint8_t y0 = g_cur_y, y1 = g_cur_y + FONT_H - 1;
    if (g_settings.cursor == 0) y0 = y1;        // UNDER
    else if (g_settings.cursor == 2) x1 = x0;   // BAR
    for (uint8_t y = y0; y <= y1; y++)
        for (uint8_t x = x0; x <= x1; x++)
            TV.set_pixel(x, y, 2);
}

// ---- Line editor -----------------------------------------------------------
// The line being typed starts at column ln_col of the row at pixel ln_y, and may
// cover several rows. ln_y moves up whenever the screen scrolls.
static uint8_t ln_col;
static int     ln_y;

// Put the text cursor on character i of the line, scrolling if it is off screen.
static void ln_goto(uint8_t i) {
    uint8_t cols = (uint8_t)(TV.hres() - 1) / FONT_W;   // where TVout wraps
    uint16_t cell = (uint16_t)ln_col + i;
    int y = ln_y + (int)(cell / cols) * FONT_H;
    while (y + FONT_H > TV.vres()) {
        TV.shift(FONT_H, UP);
        ln_y -= FONT_H;
        y -= FONT_H;
    }
    g_cur_x = (cell % cols) * FONT_W;
    g_cur_y = y;
    TV.set_cursor(g_cur_x, g_cur_y);
}

// Redraw characters from..len-1, then blank the ones up to old_len.
static void ln_draw(const unsigned char *buf, uint8_t from, uint8_t len, uint8_t old_len) {
    for (uint8_t i = from; i < len || i < old_len; i++) {
        char c = i < len ? buf[i] : ' ';
        if (c >= 'a' && c <= 'z') c -= 32;
        ln_goto(i);
        TV.print(c);
    }
}

// How many characters fit in a line at buf.
static uint8_t line_room(unsigned char *buf) {
    int room = (arrays_top - 2) - buf;   // leave a spare byte so the line can be shuffled
    if (room < 0) return 0;
    return room > LINE_MAX_LEN ? LINE_MAX_LEN : room;
}

/***************************************************************************/
// Read a line into buf, leaving txtpos on its terminating NL. The first len
// characters of buf are offered for editing (EDIT).
// Returns false if ESC was pressed and allow_break is set (INPUT).
static bool getln(char prompt, unsigned char *buf, bool allow_break, uint8_t len)
{
  const uint8_t room = line_room(buf);
  if(prompt) outchar(prompt);

  if(inStream != kStreamSerial) {    // loading a program
    while(1) {
      unsigned char c = inchar();
      if(c == NL || c == CR) break;
      if(len < room && (c >= ' ' || c == TAB)) buf[len++] = c;
    }
    line_terminator();
    txtpos = buf + len;
    *txtpos = NL;
    return true;
  }

  static const uint16_t blink_rate_table[4] = { 250, 500, 1000, 0 };
  const uint16_t blink_interval = blink_rate_table[g_settings.blink];
  uint8_t pos = len;

  ln_col = g_cur_x / FONT_W;
  ln_y = g_cur_y;
  ln_draw(buf, 0, len, 0);

  while(1)
  {
    unsigned char c;
    ln_goto(pos);

    if(!kq_count && !esc_pending && !keyboard.available()) {
      bool cur_on = true;     // visible straight away, so it can be followed while moving
      unsigned long blink_ms = millis();
      cursor_toggle();
      while(!keyboard.available()) {
        if(blink_interval > 0 && millis() - blink_ms >= blink_interval) {
          blink_ms = millis();
          cur_on = !cur_on;
          cursor_toggle();
        }
      }
      if(cur_on) cursor_toggle();
    }
    // keys queued while a program ran come first, then the keyboard
    if(esc_pending) { esc_pending = false; c = KEY_ESC; }
    else if(kq_count) c = kq_pop();
    else c = kb_read();

    switch(c)
    {
    case CR:
      if (len > 0) {
        if (len <= HISTORY_LEN) {   // a longer line would come back cut short
          memcpy(history_buf, buf, len);
          history_len = len;
        }
        ln_goto(len - 1);   // the cursor may be anywhere in the line
      }
      line_terminator();
      txtpos = buf + len;
      *txtpos = NL;
      return true;
    case KEY_LEFT:
      if(pos > 0) pos--;
      break;
    case KEY_RIGHT:
      if(pos < len) pos++;
      break;
    case KEY_UP:
    case KEY_ESC:   // clear the line
      {
        if(c == KEY_ESC && allow_break) return false;
        uint8_t old = len;
        if(c == KEY_ESC) len = 0;
        else {
          if(history_len == 0 || history_len > room) break;
          len = history_len;
          memcpy(buf, history_buf, len);
        }
        ln_draw(buf, 0, len, old);
        pos = len;
      }
      break;
    case CTRLH:
      if(pos == 0) break;
      pos--;
      len--;
      memmove(buf + pos, buf + pos + 1, len - pos);
      ln_draw(buf, pos, len, len + 1);
      break;
    default:
      if(c < ' ') break;    // unrecognised key, or the down arrow (NL)
      if(len >= room) {
        outchar(BELL);
        break;
      }
      memmove(buf + pos + 1, buf + pos, len - pos);
      buf[pos] = c;
      len++;
      ln_draw(buf, pos, len, 0);
      pos++;
    }
  }
}

/***************************************************************************/
static unsigned char *findline(void)
{
  unsigned char *line = program_start;
  while(1)
  {
    if(line == program_end)
      return line;

    if(((LINENUM *)line)[0] >= linenum)
      return line;

    // Add the line length onto the current address, to get to the next line;
    line += line[sizeof(LINENUM)];
  }
}

// Jump target lookup: the exact line numbered linenum, or NULL if it doesn't exist.
static unsigned char *findline_exact(void)
{
  unsigned char *line = findline();
  if(line == program_end || ((LINENUM *)line)[0] != linenum) return NULL;
  return line;
}

// From inside a WHILE statement, advance current_line/txtpos to just past the
// matching WEND, on this line or a later one. Returns false if there is none.
static bool skip_to_wend(void)
{
  uint8_t depth = 1;
  bool stmt = false;   // at the start of a statement?
  while(1) {
    if(*txtpos == NL) {
      if(current_line == NULL) return false;
      unsigned char *next_ln = current_line + current_line[sizeof(LINENUM)];
      if(next_ln == program_end) return false;
      current_line = next_ln;
      txtpos = current_line + sizeof(LINENUM) + sizeof(char);
      stmt = true;
      continue;
    }
    if(stmt) {
      stmt = false;
      ignore_blanks();
      if(*txtpos == '\'' || *txtpos == TOK_REM || *txtpos == TOK_DATA) {
        while(*txtpos != NL) txtpos++;
        continue;
      }
      if(*txtpos == TOK_WHILE) depth++;
      else if(*txtpos == TOK_WEND && --depth == 0) {
        txtpos++;
        return true;
      }
      if(*txtpos == NL) continue;
    }
    if(*txtpos == ':') stmt = true;
    else if(*txtpos == '"' || *txtpos == '\'') {
      unsigned char q = *txtpos++;
      while(*txtpos != q && *txtpos != NL) txtpos++;
      if(*txtpos == NL) continue;
    }
    txtpos++;
  }
}

// A loop left with GOTO keeps its stack frame. When the same loop is entered
// again, drop that frame and everything above it so the stack can't creep up.
// Stops at a GOSUB frame: loops of the caller are still live.
static void unwind_loop(char type, unsigned char var, unsigned char *pos)
{
  unsigned char *p = sp1;
  while(p < program + sizeof(program)) {
    if(p[0] == STACK_FOR_FLAG) {
      bool same = (type == STACK_FOR_FLAG && ((struct stack_for_frame *)p)->for_var == (char)var);
      p += sizeof(struct stack_for_frame);
      if(same) { sp1 = p; return; }
    } else if(p[0] == STACK_WHILE_FLAG) {
      bool same = (type == STACK_WHILE_FLAG && ((struct stack_while_frame *)p)->txtpos == pos);
      p += sizeof(struct stack_while_frame);
      if(same) { sp1 = p; return; }
    } else
      return;
  }
}

// Free all arrays. Sprites share the same area and are kept (they may have been
// drawn with SEDIT), so slide them back up to the top of it.
static void clear_arrays(void)
{
  arrays_top = string_begin;
  num_arrays = 0;
  for(uint8_t i = 0; i < num_sprites; i++) {
    arrays_top -= SPRITE_SIZE;
    memmove(arrays_top, sprite_tab[i].data, SPRITE_SIZE);
    sprite_tab[i].data = arrays_top;
  }
}

// Empty the program area before loading a new program.
static void clear_program(void)
{
  program_end = program_start;
  num_sprites = 0;
  clear_arrays();
  data_ptr = NULL;
  load_overflow = false;
}

// ---- Clipped drawing -------------------------------------------------------
// TVout takes 8-bit coordinates and draws circles (and lines at y=224) without
// bounds checks, which would write outside the framebuffer. Shapes that are
// fully on screen go straight to TVout; anything else is clipped here.
static void gfx_pixel(long x, long y, char c)
{
  if(x >= 0 && y >= 0 && x < TV.hres() && y < TV.vres())
    TV.set_pixel((uint8_t)x, (uint8_t)y, c);
}

static void gfx_line(long x0, long y0, long x1, long y1, char c)
{
  long w = TV.hres(), h = TV.vres();
  if(x0 >= 0 && x1 >= 0 && y0 >= 0 && y1 >= 0 && x0 < w && x1 < w && y0 < h && y1 < h) {
    TV.draw_line(x0, y0, x1, y1, c);
    return;
  }
  if((x0 < 0 && x1 < 0) || (y0 < 0 && y1 < 0) || (x0 >= w && x1 >= w) || (y0 >= h && y1 >= h))
    return;
  long dx = labs(x1 - x0), dy = -labs(y1 - y0), err = dx + dy;
  int8_t sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
  while(1) {
    gfx_pixel(x0, y0, c);
    if(x0 == x1 && y0 == y1) return;
    long e2 = 2 * err;
    if(e2 >= dy) { err += dy; x0 += sx; }
    if(e2 <= dx) { err += dx; y0 += sy; }
  }
}

static void gfx_circle(long x0, long y0, long r, char c)
{
  if(r < 0) return;
  if(x0 - r >= 0 && y0 - r >= 0 && x0 + r < TV.hres() && y0 + r < TV.vres()) {
    TV.draw_circle(x0, y0, r, c);
    return;
  }
  long f = 1 - r, x = 0, y = r;
  gfx_pixel(x0, y0 + r, c); gfx_pixel(x0, y0 - r, c);
  gfx_pixel(x0 + r, y0, c); gfx_pixel(x0 - r, y0, c);
  while(x < y) {
    if(f >= 0) { y--; f -= 2 * y; }
    x++;
    f += 2 * x + 1;
    gfx_pixel(x0 + x, y0 + y, c); gfx_pixel(x0 - x, y0 + y, c);
    gfx_pixel(x0 + x, y0 - y, c); gfx_pixel(x0 - x, y0 - y, c);
    gfx_pixel(x0 + y, y0 + x, c); gfx_pixel(x0 - y, y0 + x, c);
    gfx_pixel(x0 + y, y0 - x, c); gfx_pixel(x0 - y, y0 - x, c);
  }
}

/***************************************************************************/
static void toUppercaseBuffer(void)
{
  unsigned char *c = program_end+sizeof(LINENUM);
  unsigned char quote = 0;

  while(*c != NL)
  {
    // Are we in a quoted string?
    if(*c == quote)
      quote = 0;
    else if(quote == 0 && (*c == '"' || *c == '\''))
      quote = *c;
    else if(quote == 0 && *c >= 'a' && *c <= 'z')
      *c = *c + 'A' - 'a';
    c++;
  }
}

/***************************************************************************/
void printline()
{
  LINENUM line_num;

  line_num = *((LINENUM *)(list_line));
  list_line += sizeof(LINENUM) + sizeof(char);

  printUnum(line_num);
  outchar(' ');
  untoken(list_line, 1, NULL, NULL);
  list_line += list_line[-1] - sizeof(LINENUM) - sizeof(char);   // on to the next line
  line_terminator();
}

/***************************************************************************/
static short int expr4(void)
{
  ignore_blanks();

  if( *txtpos == '-' ) {
    bool neg = false;
    while( *txtpos == '-' ) {   // a loop, so a run of them can't exhaust the stack
      neg = !neg;
      txtpos++;
      ignore_blanks();
    }
    short int v = expr4();
    return neg ? -v : v;
  }

  if(at_string()) {
    fail(ERR_NUMBER);
    return 0;
  }

  if(*txtpos == '$')
  {
    short int a = 0;
    txtpos++;
    while(1) {
      if(*txtpos >= '0' && *txtpos <= '9') a = a*16 + (*txtpos - '0');
      else if(*txtpos >= 'A' && *txtpos <= 'F') a = a*16 + (*txtpos - 'A' + 10);
      else break;
      txtpos++;
    }
    return a;
  }

  if(*txtpos >= '0' && *txtpos <= '9')
  {
    // 32768-65535 wrap to negative, so that 40000 works as a line number
    unsigned short a = 0;
    do 	{
      if(a > 6553 || (a == 6553 && *txtpos > '5')) fail(ERR_BIG);
      a = a*10 + *txtpos - '0';
      txtpos++;
    }
    while(*txtpos >= '0' && *txtpos <= '9');
    return a;
  }

  // Is it a function or variable reference?
  if((txtpos[0] >= 'A' && txtpos[0] <= 'Z') || is_token(txtpos[0]))
  {
    short int a;
    // Is it a variable or array reference (single alpha, possibly followed by '(')
    if(txtpos[0] <= 'Z' && (txtpos[1] < 'A' || txtpos[1] > 'Z'))
    {
      unsigned char vname = *txtpos++;
      if(*txtpos == '(') {
        // array element read: A(idx)
        txtpos++;
        short int idx = expression();
        if(expression_error || *txtpos != ')') goto expr4_error;
        txtpos++;
        short int *elem = array_ptr(vname, idx);
        if(!elem) goto expr4_error;
        return *elem;
      }
      return ((short int *)variables_begin)[vname - 'A'];
    }

    // Is it a function with a single parameter
    scantable(func_tab);
    if(table_index == FUNC_UNKNOWN) {
      unsigned char *p = txtpos;
      while(*p >= 'A' && *p <= 'Z') p++;
      if(*p == '(') fail(ERR_FUNCTION);
      goto expr4_error;
    }

    unsigned char f = table_index;

    // Zero-argument functions — handle before the '(' check
    if(f == FUNC_INKEY) {
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      kq_drain();
      if(esc_pending) return 0;   // left for breakcheck, so ESC always stops the program
      int k = kq_pop();
      return k < 0 ? 0 : (short int)k;
    }
    if(f == FUNC_MILLIS) {
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      return (short int)millis();
    }
    if(f == FUNC_SCRW) {
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      return (short int)(TV.hres() / FONT_W);
    }
    if(f == FUNC_SCRH) {
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      return (short int)(TV.vres() / FONT_H);
    }
#ifdef ENABLE_EEPROM
    if(f == FUNC_ESIZE) {    // bytes in each EEPROM slot
      if(*txtpos == '(') { txtpos++; if(*txtpos == ')') txtpos++; }
      refresh_ecard();
      return (short int)ee_slot_size(ee_slot_count());
    }
#endif

    // String argument, handled before the generic numeric-arg path
    if(f == FUNC_LEN || f == FUNC_ASC || f == FUNC_VAL)
      return str_to_num(f);

    if(*txtpos != '(')
      goto expr4_error;

    txtpos++;
    a = expression();
    if(*txtpos != ')')
      goto expr4_error;
    txtpos++;
    switch(f)
    {
    case FUNC_PEEK:
      if((unsigned short)a >= kRamSize) fail(ERR_VALUE);
      if(expression_error) return 0;
      return program[a];

    case FUNC_ABS:
      if(a < 0)
        return -a;
      return a;

    case FUNC_AREAD:
      // channels 0-7 are pins 24-31; pins 0-7 are the keyboard, SD card and SPI
      if(a >= 0 && a < 8) a += 24;
      pinMode( a, INPUT );
      return analogRead( a );
    case FUNC_DREAD:
      pinMode( a, INPUT );
      return digitalRead( a );

    case FUNC_RND:
      return random( a );

    case FUNC_SQR:
      if(a < 0) { fail(ERR_VALUE); return 0; }
      return (short int)sqrt((float)a);

    case FUNC_SGN:
      if(a < 0) return -1;
      if(a > 0) return 1;
      return 0;

    case FUNC_CHR:
      return a; // returns the code unchanged; PRINT detects CHR and calls outchar

    case FUNC_SIN:
      return sin_deg(a);

    case FUNC_COS:
      return sin_deg(a % 360 + 90);

#ifdef ENABLE_EEPROM
    case FUNC_ESLOT:         // what slot a holds: 0 empty, 1 program, 2 data; -1 no such slot
      {
        refresh_ecard();
        uint8_t sc = ee_slot_count();
        if(a < 0 || a >= (short int)sc) return -1;
        uint8_t first = ee_read((long)a * ee_slot_size(sc));
        if(first == 0x00 || first == 0xFF) return 0;
        return first == EE_DATA_MARK ? 2 : 1;
      }
    case FUNC_ELEN:          // bytes of data EWRITE saved in slot a, 0 if it holds none
      {
        refresh_ecard();
        uint8_t sc = ee_slot_count();
        if(a < 0 || a >= (short int)sc) { fail(ERR_SLOT); return 0; }
        long base = (long)a * ee_slot_size(sc);
        if(ee_read(base) != EE_DATA_MARK) return 0;
        return (short int)(ee_read(base + 1) + 256 * ee_read(base + 2));
      }
#endif
    }
  }

  if(*txtpos == '(')
  {
    short int a;
    txtpos++;
    a = expression();
    if(*txtpos != ')')
      goto expr4_error;

    txtpos++;
    return a;
  }

expr4_error:
  fail(ERR_SYNTAX);
  return 0;

}

/***************************************************************************/
static short int expr3(void)
{
  short int a,b;

  a = expr4();

  while(1)
  {
    ignore_blanks(); // fix for eg:  100 a = a + 1
    if(*txtpos == '*')
    {
      txtpos++;
      b = expr4();
      a *= b;
    }
    else if(*txtpos == '/')
    {
      txtpos++;
      b = expr4();
      if(b != 0)
        a /= b;
      else
        fail(ERR_DIV0);
    }
    else if(*txtpos == '%')
    {
      txtpos++;
      b = expr4();
      if(b != 0)
        a %= b;
      else
        fail(ERR_DIV0);
    }
    else
      return a;
  }
}

/***************************************************************************/
static short int expr2(void)
{
  short int a,b;

  if(*txtpos == '-' || *txtpos == '+')
    a = 0;
  else
    a = expr3();

  while(1)
  {
    if(*txtpos == '-')
    {
      txtpos++;
      b = expr3();
      a -= b;
    }
    else if(*txtpos == '+')
    {
      txtpos++;
      b = expr3();
      a += b;
    }
    else
      return a;
  }
}
/***************************************************************************/
static short int expr_relop(void)
{
  short int a,b;

  if(at_string()) return str_compare();

  a = expr2();

  if(expression_error) return a;

  ignore_blanks();
  scantable(relop_tab);
  if(table_index == RELOP_UNKNOWN)
    return a;

  switch(table_index)
  {
  case RELOP_GE:
    b = expr2();
    if(a >= b) return 1;
    break;
  case RELOP_NE:
  case RELOP_NE_BANG:
    b = expr2();
    if(a != b) return 1;
    break;
  case RELOP_GT:
    b = expr2();
    if(a > b) return 1;
    break;
  case RELOP_EQ:
    b = expr2();
    if(a == b) return 1;
    break;
  case RELOP_LE:
    b = expr2();
    if(a <= b) return 1;
    break;
  case RELOP_LT:
    b = expr2();
    if(a < b) return 1;
    break;
  }
  return 0;
}

/***************************************************************************/
static short int expression(void)
{
  if(stack_free() < STACK_RESERVE) {   // nested too deeply
    fail(ERR_NEST);
    return 0;
  }
  short int a = expr_relop();
  if(expression_error) return a;
  while(1) {
    ignore_blanks();
    scantable(logop_tab);
    if(table_index == LOGOP_UNKNOWN) return a;
    unsigned char op = table_index;
    short int b = expr_relop();
    if(expression_error) return a;
    // Bitwise, as in most BASICs. Comparisons yield 0/1, so conditions still work.
    a = (op == LOGOP_AND) ? (a & b) : (a | b);
  }
}

// Advance data_ptr to the next DATA value, skipping commas and finding new DATA
// lines as needed.  data_ptr == NULL on entry means "start from program_start".
// Returns true with data_ptr pointing at the first character of the value;
// returns false (and sets data_ptr = program_end) when no more data exists.
static bool data_advance(void) {
    bool search = (data_ptr == NULL);
    unsigned char *p = search ? program_start : data_ptr;

    if (!search) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == ',') { p++; while (*p == ' ' || *p == '\t') p++; }
        if (*p == NL)  { p++; search = true; }
    }

    if (search) {
        for (;;) {
            if (p >= program_end) { data_ptr = program_end; return false; }
            unsigned char *t = p + sizeof(LINENUM) + 1;
            while (*t == ' ' || *t == '\t') t++;
            if (*t == TOK_DATA) {
                t++;
                while (*t == ' ' || *t == '\t') t++;
                if (*t != NL) { data_ptr = t; return true; }
            }
            p += p[sizeof(LINENUM)];
        }
    }

    if (p >= program_end) { data_ptr = program_end; return false; }
    data_ptr = p;
    return true;
}

/***************************************************************************/
void loop()
{
  unsigned char *start;
  unsigned char *newEnd;
  unsigned char linelen;
  boolean isDigital;
  boolean alsoWait;
  boolean chainRun;        // CHAIN/ECHAIN: run the program once loaded
  boolean dataWrite;       // EWRITE (true) or EREAD
  unsigned char nextVar = 0;
  uint8_t edit_len = 0;    // EDIT: length of the line waiting at the prompt
  int val;

#ifdef ENABLE_TONES
  TV.noTone();
#endif

  program_start = program;
  program_end = program_start;
  sp1 = program+sizeof(program);  // Needed for printnum
  stack_limit = program+sizeof(program)-STACK_SIZE;
  variables_begin = stack_limit - 27*VAR_SIZE;
  string_begin = variables_begin - 26*STRING_SIZE;
  memset(string_begin, 0, 26u*STRING_SIZE + 27u*VAR_SIZE);  // BYE comes back through here
  clear_program();

warmstart:
  // this signifies that it is running in 'direct' mode.
  data_ptr = NULL;
ready:
  // READY. after every command, as on a C64, always at the start of a line
  if(outStream == kStreamSerial && g_cur_x != 0) line_terminator();
  printmsg(okmsg);

prompt:
  // Errors come straight here, so leave 'run' mode or the next direct command
  // would carry on running the failed program.
  current_line = 0;
  sp1 = program+sizeof(program);
  input_buf = program_end+sizeof(LINENUM);
  expression_error = 0;
  if( triggerRun ){
    triggerRun = false;
    current_line = program_start;
    goto execline;
  }
  if( g_load_line_count >= 0 ) {
    int16_t n = g_load_line_count;
    g_load_line_count = -1;
    printnum((int)n);
    printmsg(linesloadedmsg);
    if(load_overflow) { load_overflow = false; goto qsorry; }
    goto warmstart;
  }

  getln( 0, program_end+sizeof(LINENUM), false, edit_len );   // no prompt character: READY. is the prompt
  edit_len = 0;
  toUppercaseBuffer();
  crunch(program_end+sizeof(LINENUM));

  txtpos = program_end+sizeof(unsigned short);

  // Find the end of the freshly entered line
  while(*txtpos != NL)
    txtpos++;

  // Move it to the end of program_memory
  {
    unsigned char *dest;
    dest = arrays_top-1;
    while(1)
    {
      *dest = *txtpos;
      if(txtpos == program_end+sizeof(unsigned short))
        break;
      dest--;
      txtpos--;
    }
    txtpos = dest;
  }

  // Now see if we have a line number
  linenum = testnum();
  ignore_blanks();
  if(linenum == 0)
    goto direct;

  if(linenum == 0xFFFF)
    FAIL(ERR_LINENO);

  // Find the length of what is left, including the (yet-to-be-populated) line header
  linelen = 0;
  while(txtpos[linelen] != NL)
    linelen++;
  linelen++; // Include the NL in the line length
  linelen += sizeof(unsigned short)+sizeof(char); // Add space for the line number and line length

  // Now we have the number, add the line header.
  txtpos -= 3;
  *((unsigned short *)txtpos) = linenum;
  txtpos[sizeof(LINENUM)] = linelen;


  // Merge it into the rest of the program
  start = findline();

  // Refuse a line that doesn't fit, before touching the one it replaces
  if(txtpos[sizeof(LINENUM)+sizeof(char)] != NL)
  {
    int spare = (arrays_top - program_end) - (int)linelen;
    if(start != program_end && *((LINENUM *)start) == linenum)
      spare += start[sizeof(LINENUM)];
    if(spare < MIN_FREE)
    {
      load_overflow = (inStream != kStreamSerial);
      goto qsorry;
    }
  }

  // If a line with that number exists, then remove it
  if(start != program_end && *((LINENUM *)start) == linenum)
  {
    unsigned char *dest, *from;
    unsigned tomove;

    from = start + start[sizeof(LINENUM)];
    dest = start;

    tomove = program_end - from;
    while( tomove > 0)
    {
      *dest = *from;
      from++;
      dest++;
      tomove--;
    }
    program_end = dest;
  }

  if(txtpos[sizeof(LINENUM)+sizeof(char)] == NL) // If the line has no txt, it was just a delete
    goto prompt;



  // Make room for the new line, either all in one hit or lots of little shuffles
  while(linelen > 0)
  {
    unsigned int tomove;
    unsigned char *from,*dest;
    unsigned int space_to_make;

    space_to_make = txtpos - program_end;

    if(space_to_make > linelen)
      space_to_make = linelen;
    newEnd = program_end+space_to_make;
    tomove = program_end - start;


    // Source and destination - as these areas may overlap we need to move bottom up
    from = program_end;
    dest = newEnd;
    while(tomove > 0)
    {
      from--;
      dest--;
      *dest = *from;
      tomove--;
    }

    // Copy over the bytes into the new space
    for(tomove = 0; tomove < space_to_make; tomove++)
    {
      *start = *txtpos;
      txtpos++;
      start++;
      linelen--;
    }
    program_end = newEnd;
  }
  goto prompt;

// FAIL(code) comes to report; these two are shorthand for the most common errors
qsorry:
  fail(ERR_MEMORY);
  goto report;

qwhat:
  fail(ERR_SYNTAX);

report:
#ifdef ENABLE_TONES
  TV.noTone();
#endif
  if(g_cur_x > 0) line_terminator();   // after PRINT ...;
  print_error();
  if(current_line != NULL)
  {
    printmsgNoNL(inmsg);
    printUnum(((LINENUM *)current_line)[0]);
    line_terminator();
    // Show the line, with ^ in front of the place that wasn't understood
    if(expression_error <= ERR_STRING &&
       err_pos >= current_line && err_pos < current_line + current_line[sizeof(LINENUM)])
    {
      unsigned char *p = current_line + sizeof(LINENUM) + sizeof(char);
      printUnum(((LINENUM *)current_line)[0]);
      outchar(' ');
      untoken(p, 1, NULL, err_pos);
      line_terminator();
    }
  }
  else
    line_terminator();
  goto warmstart;

do_break:
#ifdef ENABLE_TONES
  TV.noTone();
#endif
  if(g_cur_x > 0) line_terminator();
  printmsgNoNL(breakmsg);
  if(current_line != NULL && current_line != program_end) {
    printmsgNoNL(inmsg);
    printUnum(((LINENUM *)current_line)[0]);
  }
  line_terminator();
  goto warmstart;

run_next_statement:
  while(*txtpos == ':')
    txtpos++;
  ignore_blanks();
  // if the ELSE clause follows, skip it — the true branch just completed
  if(*txtpos == TOK_ELSE)
    while(*txtpos != NL) txtpos++;
  if(*txtpos == NL)
    goto execnextline;
  goto interperateAtTxtpos;

direct:
  txtpos = program_end+sizeof(LINENUM);
  for(input_buf = txtpos; *input_buf != NL; input_buf++);
  input_buf++;   // INPUT must not overwrite the line being executed
  ignore_blanks();
  if(*txtpos == NL)
    goto prompt;

interperateAtTxtpos:
  expression_error = 0;
  if(breakcheck())
    goto do_break;

  scantable(keywords);

  switch(table_index)
  {
  case KW_DELAY:
    expression_error = 0;
    val = expression();
    if(expression_error || !at_eol()) goto qwhat;
    if(wait_ms(val > 0 ? val : 0)) goto do_break;
    goto run_next_statement;

  case KW_FILES:
    goto files;
  case KW_LIST:
    goto list;
  case KW_CHAIN:
  case KW_LOAD:
    chainRun = (table_index == KW_CHAIN);
    goto load;
  case KW_MEM:
    goto mem;
  case KW_NEW:
    if(!at_eol())
      goto qwhat;
    memset(string_begin, 0, 26u * STRING_SIZE);
    clear_program();
    goto warmstart;
  case KW_RUN:   // RUN [line]
    linenum = testnum();
    if(!at_eol()) goto qwhat;
    start = linenum ? findline_exact() : program_start;
    if(start == NULL) FAIL(ERR_NOLINE);
    data_ptr = NULL;
    sp1 = program+sizeof(program);
    clear_arrays();
    current_line = start;
    goto execline;
  case KW_SAVE:
    goto save;
  case KW_NEXT:
    goto next;
  case KW_LET:
    goto assignment;
  case KW_IF:
    {
      short int val;
      ignore_blanks();

      expression_error = 0;
      val = expression();   // also handles string comparisons
      if(expression_error || *txtpos == NL)
        goto qwhat;

      // consume optional THEN
      if(*txtpos == TOK_THEN) {
        txtpos++;
        ignore_blanks();
      }

      if(val != 0) {
        // true branch: bare line number = GOTO
        if(*txtpos >= '0' && *txtpos <= '9') {
          linenum = testnum();
          goto jump;
        }
        // otherwise execute the statement; KW_ELSE will skip the else clause
        goto interperateAtTxtpos;
      }

      // false branch: scan forward for ELSE, skipping quoted strings
      {
        unsigned char q = 0;
        while(*txtpos != NL) {
          if(q) {
            if(*txtpos == q) q = 0;
            txtpos++;
          } else if(*txtpos == '"' || *txtpos == '\'') {
            q = *txtpos++;
          } else if(*txtpos == TOK_ELSE) {
            txtpos++;
            ignore_blanks();
            if(*txtpos >= '0' && *txtpos <= '9') {
              linenum = testnum();
              goto jump;
            }
            if(*txtpos != NL) goto interperateAtTxtpos;
            goto execnextline;
          } else {
            txtpos++;
          }
        }
        // ELSE not on the IF line; check if the very next program line starts with ELSE
        if(current_line != NULL) {
          unsigned char *next_ln = current_line + current_line[sizeof(LINENUM)];
          if(next_ln != program_end) {
            unsigned char *p = next_ln + sizeof(LINENUM) + sizeof(char);
            while(*p == SPACE || *p == TAB) p++;
            if(*p == TOK_ELSE) {
              p++;
              while(*p == SPACE || *p == TAB) p++;
              current_line = next_ln;
              txtpos = p;
              if(*txtpos != NL) goto interperateAtTxtpos;
              goto execnextline;
            }
          }
        }
        goto execnextline;
      }
    }

  case KW_ELSE:
    goto execnextline; // true branch already ran; skip the else clause

  case KW_GOTO:
    expression_error = 0;
    linenum = expression();
    if(expression_error || !at_eol())
      goto qwhat;
  jump:
    start = findline_exact();
    if(start == NULL) FAIL(ERR_NOLINE);
    current_line = start;
    goto execline;

  case KW_GOSUB:
    goto gosub;
  case KW_RETURN:
    goto gosub_return;
  case KW_REM:
  case KW_QUOTE:
  case KW_DATA:
    goto execnextline;	// Ignore line completely
  case KW_READ:
    goto read_stmt;
  case KW_RESTORE:
    if(!at_eol()) goto qwhat;
    data_ptr = NULL;
    goto run_next_statement;
  case KW_FOR:
    goto forloop;
  case KW_INPUT:
    goto input;
  case KW_PRINT:
  case KW_QMARK:
    goto print;
  case KW_POKE:
    goto poke;
  case KW_END:
  case KW_STOP:
    // This is the easy way to end - set the current line to the end of program attempt to run it
    if(!at_eol())
      goto qwhat;
    current_line = program_end;
    goto execline;
  case KW_BYE:
    // Warm restart, like SYS 64738 on a C64: clear the screen, show the banner
    TV.clear_screen();
    print_welcome_setup();
    return;

  case KW_AWRITE:  // AWRITE <pin>, HIGH|LOW
    isDigital = false;
    goto awrite;
  case KW_DWRITE:  // DWRITE <pin>, HIGH|LOW
    isDigital = true;
    goto dwrite;

  case KW_CLS:
    goto cls;
  case KW_LOCATE:
    goto locate;
  case KW_PIXEL:
    goto do_pixel;
  case KW_LINE:
    goto do_line;
  case KW_BOX:
    goto do_box;
  case KW_CIRCLE:
    goto do_circle;
  case KW_DIM:
    goto dim_stmt;
  case KW_PLOT:
    goto do_plot;
  case KW_SDEF:
    {
      short int id;
      expression_error = 0;
      id = expression();
      if(expression_error || id < 0 || id > 255) FAIL(ERR_VALUE);

      // Find or create
      int idx = -1;
      for(int i=0; i<num_sprites; i++) {
        if(sprite_tab[i].id == (unsigned char)id) { idx = i; break; }
      }

      unsigned char *sdata;
      if(idx == -1) {
        if(num_sprites >= MAX_SPRITES) FAIL(ERR_SPRITES);
        if(arrays_top - program_end < SPRITE_SIZE + MIN_FREE) goto qsorry;
        arrays_top -= SPRITE_SIZE;
        sdata = arrays_top;
        sprite_tab[num_sprites].id = (unsigned char)id;
        sprite_tab[num_sprites].data = sdata;
        num_sprites++;
      } else {
        sdata = sprite_tab[idx].data;
      }

      for(int i=0; i<SPRITE_SIZE; i++) {
        ignore_blanks();
        if(*txtpos != ',') goto qwhat;
        txtpos++;
        expression_error = 0;
        short int b = expression();
        if(expression_error) goto qwhat;
        sdata[i] = (unsigned char)b;
      }
      goto run_next_statement;
    }

  case KW_SPRITE:
    {
      short int id, x, y, c = 1;
      expression_error = 0;
      id = expression();
      if(expression_error) goto qwhat;
      ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
      x = expression(); if(expression_error) goto qwhat;
      ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
      y = expression(); if(expression_error) goto qwhat;
      ignore_blanks();
      if(*txtpos == ',') {
        txtpos++;
        c = expression();
        if(expression_error) goto qwhat;
      }
      if(!at_eol()) goto qwhat;

      // Find sprite
      unsigned char *sdata = NULL;
      for(int i=0; i<num_sprites; i++) {
        if(sprite_tab[i].id == (unsigned char)id) { sdata = sprite_tab[i].data; break; }
      }
      if(!sdata) FAIL(ERR_SPRITE);

      uint8_t sw = TV.hres();
      uint8_t sh = TV.vres();
      for(int i=0; i<SPRITE_SIZE; i++) {
        int py = y + i;
        if(py < 0 || py >= sh) continue;
        unsigned char b = sdata[i];
        for(int j=0; j<8; j++) {
          int px = x + j;
          if(px < 0 || px >= sw) continue;
          if(b & (0x80 >> j)) {
            TV.set_pixel((uint8_t)px, (uint8_t)py, (char)c);
          }
        }
      }
      goto run_next_statement;
    }

  case KW_ON:
    goto on_stmt;
  case KW_WHILE:
    goto while_stmt;
  case KW_WEND:
    goto wend_stmt;

  case KW_RSEED:
    goto rseed;

#ifdef ENABLE_TONES
  case KW_TONEW:
  case KW_TONE:
    alsoWait = (table_index == KW_TONEW);
    goto tonegen;
  case KW_NOTONE:
    goto tonestop;
#endif

#ifdef ENABLE_EEPROM
  case KW_EFORMAT:
    goto eformat;
  case KW_ESAVE:
    goto esave;
  case KW_ELOAD:
  case KW_ECHAIN:
    chainRun = (table_index == KW_ECHAIN);
    goto eload;
  case KW_ELIST:
    goto elist;
  case KW_EPARTITION:
    goto epartition;
  case KW_EWRITE:
  case KW_EREAD:
    dataWrite = (table_index == KW_EWRITE);
    goto edata;
#endif

  case KW_SEDIT:
    {
      short int id;
      expression_error = 0;
      id = expression();
      if(expression_error || id < 0 || id > 255) FAIL(ERR_VALUE);

      // Find or create sprite data
      int idx = -1;
      for(int i=0; i<num_sprites; i++) {
        if(sprite_tab[i].id == (unsigned char)id) { idx = i; break; }
      }

      unsigned char *sdata;
      if(idx == -1) {
        if(num_sprites >= MAX_SPRITES) FAIL(ERR_SPRITES);
        if(arrays_top - program_end < SPRITE_SIZE + MIN_FREE) goto qsorry;
        arrays_top -= SPRITE_SIZE;
        sdata = arrays_top;
        for(int i=0; i<8; i++) sdata[i] = 0; // init empty
        sprite_tab[num_sprites].id = (unsigned char)id;
        sprite_tab[num_sprites].data = sdata;
        num_sprites++;
      } else {
        sdata = sprite_tab[idx].data;
      }

      TV.clear_screen();
      TV.select_font(font4x6);
      TV.set_cursor(0,0); TV.print("SPRITE EDITOR - ID:"); TV.print(id);
      TV.set_cursor(0,210); TV.print("WASD:MOVE SPACE:TOGGLE ENTER:SAVE");

      uint8_t cx = 0, cy = 0;
      bool editing = true;
      while(editing) {
        // Draw 8x8 grid (zoomed)
        for(int r=0; r<8; r++) {
          for(int c=0; c<8; c++) {
            bool set = (sdata[r] & (0x80 >> c));
            TV.draw_rect(c*16 + 40, r*16 + 30, 14, 14, 1, set ? 1 : 0);
          }
        }
        // Draw cursor (XOR box)
        TV.draw_rect(cx*16 + 40, cy*16 + 30, 14, 14, 2);

        // Wait for key
        while(!keyboard.available());
        int k = kb_read();

        // Erase cursor for next move
        TV.draw_rect(cx*16 + 40, cy*16 + 30, 14, 14, 2);

        if(k == 'w' || k == 'W') { if(cy > 0) cy--; }
        else if(k == 's' || k == 'S') { if(cy < 7) cy++; }
        else if(k == 'a' || k == 'A') { if(cx > 0) cx--; }
        else if(k == 'd' || k == 'D') { if(cx < 7) cx++; }
        else if(k == ' ') { sdata[cy] ^= (0x80 >> cx); }
        else if(k == 'c' || k == 'C') { for(int i=0; i<8; i++) sdata[i] = 0; }
        else if(k == 'i' || k == 'I') { for(int i=0; i<8; i++) sdata[i] = ~sdata[i]; }
        else if(k == CR || k == NL || k == KEY_ESC) { editing = false; }
      }
      TV.select_font(DISPLAY_FONT);
      TV.clear_screen();
      g_cur_x = 0; g_cur_y = 0;
      goto warmstart;
    }

  case KW_SETTINGS:
    goto settings_menu;

  case KW_DEMOS:
    goto demos_menu;

  case KW_DUMP:
    goto dump;

  case KW_HELP:
    goto help_menu;

  case KW_EDIT:
    {
      // EDIT line - put the line back at the prompt to be changed
      linenum = testnum();
      if(linenum == 0 || !at_eol()) goto qwhat;
      start = findline_exact();
      if(start == NULL) FAIL(ERR_NOLINE);
      unsigned char *buf = program_end + sizeof(LINENUM);
      unsigned char *text = start + sizeof(LINENUM) + sizeof(char);
      uint16_t n = untoken(text, 0, NULL, NULL);   // its length, keywords spelled out
      char num[6];
      ultoa(linenum, num, 10);
      uint8_t digits = strlen(num);
      if((int)n + digits + 1 > line_room(buf)) goto qsorry;
      memcpy(buf, num, digits);
      buf[digits] = ' ';
      untoken(text, 2, buf + digits + 1, NULL);
      edit_len = digits + 1 + n;
      goto prompt;
    }

  case KW_WORDPRO:
  case KW_SHEET:
    // The built-in apps (apps.ino). They use the free memory for their document.
    if(!at_eol()) goto qwhat;
    if(!(table_index == KW_WORDPRO ? app_wordpro() : app_sheet())) goto qsorry;
    TV.clear_screen();
    g_cur_x = 0; g_cur_y = 0;
    goto warmstart;

  case KW_DEFAULT:
    goto assignment;
  default:
    break;
  }

execnextline:
  if(current_line == NULL)		// a direct command has finished
    goto ready;
  current_line +=	 current_line[sizeof(LINENUM)];

execline:
  if(current_line == program_end) // Out of lines to run
    goto warmstart;
  txtpos = current_line+sizeof(LINENUM)+sizeof(char);
  goto interperateAtTxtpos;

#ifdef ENABLE_EEPROM
elist:
  refresh_ecard();
  {
    uint8_t sc = ee_slot_count();
    int ss = ee_slot_size(sc);
    ignore_blanks();
    if (at_eol()) {
      // No argument: print directory of all slots
      printnum(sc); printmsgNoNL(ee_slotsMsg); printnum(ss); printmsgNoNL(ee_eachMsg);
      line_terminator();
      for (int s = 0; s < sc; s++) {
        printnum(s); outchar(':'); outchar(' ');
        int used = ee_slot_used(s, ss);
        if (used == 0) printmsgNoNL(ee_emptyMsg);
        else {
          printnum(used); printmsgNoNL(ee_bytesMsg2);
          if (ee_read((long)s * ss) == EE_DATA_MARK) printmsgNoNL(ee_dataMsg);
        }
        line_terminator();
        if (breakcheck()) goto execnextline;
      }
    } else {
      // Argument: list the contents of that slot
      expression_error = 0;
      val = expression();
      if (expression_error || val < 0 || val >= (int)sc) FAIL(ERR_SLOT);
      long base = (long)val * ss;
      if (ee_read(base) == EE_DATA_MARK) FAIL(ERR_ISDATA);
      for (int i = 0; i < ss; i++) {
        if (breakcheck()) break;
        uint8_t b = ee_read(base + i);
        if (b == '\0') break;
        if (((b < ' ') || (b > '~')) && (b != NL) && (b != CR))
          outchar('?');
        else
          outchar(b);
      }
    }
  }
  goto execnextline;

eformat:
  // EFORMAT       — erase all slots, partition structure unchanged
  // EFORMAT N     — erase slot N only
  refresh_ecard();
  {
    uint8_t sc = ee_slot_count();
    int ss = ee_slot_size(sc);
    ignore_blanks();
    if (at_eol()) {
      // Erase all program data; leave the slot header intact
      int data_area = ee_data_area();
      for (int i = 0; i < data_area; i++) {
        if ((i & 0x03f) == 0x20) outchar('.');
        ee_write(i, 0);
      }
    } else {
      // Erase one slot
      expression_error = 0;
      val = expression();
      if (expression_error || val < 0 || val >= (int)sc) FAIL(ERR_SLOT);
      long base = (long)val * ss;
      for (int i = 0; i < ss; i++) {
        if ((i & 0x03f) == 0x20) outchar('.');
        ee_write(base + i, 0);
      }
    }
    outchar(NL);
  }
  goto execnextline;

epartition:
  // EPARTITION    — reset to 1 slot (whole chip)
  // EPARTITION N  — repartition into N equal slots (erases all data)
  refresh_ecard();
  {
    uint8_t new_sc = 1;
    ignore_blanks();
    if (!at_eol()) {
      expression_error = 0;
      val = expression();
      if (expression_error || val < 1 || val > 255) FAIL(ERR_VALUE);
      if (ee_data_area() / val < 8) FAIL(ERR_VALUE);  // would make slots too small
      new_sc = (uint8_t)val;
    }
    int data_area = ee_data_area();
    for (int i = 0; i < data_area; i++) {
      if ((i & 0x03f) == 0x20) outchar('.');
      ee_write(i, 0);
    }
    ee_write(data_area,     EE_MAGIC);
    ee_write(data_area + 1, new_sc);
    ee_write(data_area + 2, 0);
    ee_write(data_area + 3, 0);
    outchar(NL);
    printnum(new_sc); printmsgNoNL(ee_slotsMsg);
    printnum(data_area / new_sc); printmsgNoNL(ee_eachMsg);
    line_terminator();
  }
  goto execnextline;

esave:
  {
    refresh_ecard();
    uint8_t sc = ee_slot_count();
    int ss = ee_slot_size(sc);
    int slot = 0;
    ignore_blanks();
    if (!at_eol()) {
      expression_error = 0;
      slot = expression();
      if (expression_error || slot < 0 || slot >= (int)sc) FAIL(ERR_SLOT);
    }
    // Pre-check: refuse if the program is too large for the slot
    int save_bytes = count_save_bytes();
    if (save_bytes > ss) FAIL(ERR_TOOBIG);
    // Write program to slot, then null-terminate
    eepos = (long)slot * ss;
    outStream = kStreamEEProm;
    list_line = program_start;
    while (list_line != program_end)
      printline();
    outStream = kStreamSerial;
    ee_write(eepos, 0);  // explicit null terminator
    goto warmstart;
  }


eload:
  refresh_ecard();
  {
    uint8_t sc = ee_slot_count();
    int ss = ee_slot_size(sc);
    int slot = 0;
    ignore_blanks();
    if (!at_eol()) {
      expression_error = 0;
      slot = expression();
      if (expression_error || slot < 0 || slot >= (int)sc) FAIL(ERR_SLOT);
    }
    if (ee_slot_used(slot, ss) == 0) FAIL(ERR_EMPTY);   // keep the current program
    if (ee_read((long)slot * ss) == EE_DATA_MARK) FAIL(ERR_ISDATA);
    clear_program();
    runAfterLoad = chainRun;
    eepos     = (long)slot * ss;
    eepos_end = eepos + ss;
    inStream = kStreamEEProm;
    inhibitOutput = true;
  }
  goto warmstart;

edata:
  // EWRITE slot, items   — save numbers, strings and whole arrays in a slot
  // EREAD slot, items    — load them back; the list must match what was saved
  // Items: A (a number), A$ (a string), A() (an array). The slot holds
  // EE_DATA_MARK, the length (2 bytes, low first), then the items in order.
  refresh_ecard();
  {
    uint8_t sc = ee_slot_count();
    int ss = ee_slot_size(sc);
    expression_error = 0;
    val = expression();
    if (expression_error) goto qwhat;
    if (val < 0 || val >= (int)sc) FAIL(ERR_SLOT);
    long base = (long)val * ss;
    ignore_blanks();
    if (*txtpos != ',') goto qwhat;
    unsigned char *list = ++txtpos;
    // First pass: check the list and add up its size
    long total = 0;
    while (true) {
      uint16_t n;
      if (!data_item(&n)) goto report;
      total += n;
      ignore_blanks();
      if (*txtpos != ',') break;
      txtpos++;
    }
    if (!at_eol()) goto qwhat;
    unsigned char *after = txtpos;
    if (dataWrite) {
      if (total + 3 > ss) FAIL(ERR_TOOBIG);
      unsigned char head[3] = { EE_DATA_MARK, (unsigned char)(total & 0xFF), (unsigned char)(total >> 8) };
      ee_write_block(base, head, 3);
    } else {
      uint8_t first = ee_read(base);
      if (first == 0x00 || first == 0xFF) FAIL(ERR_EMPTY);
      if (first != EE_DATA_MARK || ee_read(base + 1) + 256L * ee_read(base + 2) != total) FAIL(ERR_MISMATCH);
    }
    // Second pass: copy each item
    long addr = base + 3;
    txtpos = list;
    while (true) {
      uint16_t n;
      unsigned char *p = data_item(&n);
      if (dataWrite) ee_write_block(addr, p, n);
      else {
        for (uint16_t i = 0; i < n; i++) p[i] = ee_read(addr + i);
        if (n == STRING_SIZE && p >= string_begin && p < variables_begin) p[STRING_SIZE - 1] = 0;
      }
      addr += n;
      ignore_blanks();
      if (*txtpos != ',') break;
      txtpos++;
    }
    txtpos = after;
  }
  goto run_next_statement;
#endif /* ENABLE_EEPROM */

input:
  {
    unsigned char var;
    short int value;
    unsigned char *saved_txtpos;
    unsigned char *stmt = txtpos;   // to ask again after a bad number

    ignore_blanks();

    // Optional prompt string: INPUT "Enter: "; A  or  INPUT "msg", A
    if(*txtpos == '"' || *txtpos == '\'') {
      print_quoted_string();
      ignore_blanks();
      if(*txtpos == ',' || *txtpos == ';') txtpos++;
      ignore_blanks();
    }

    if(*txtpos < 'A' || *txtpos > 'Z')
      goto qwhat;

    // String input: INPUT A$
    if(txtpos[1] == '$') {
      unsigned char sname = txtpos[0]; txtpos += 2;
      ignore_blanks();
      if(!at_eol()) goto qwhat;
      saved_txtpos = txtpos;
      if(!getln('?', input_buf, true, 0)) goto do_break;
      unsigned char *src  = input_buf;
      unsigned char *dest = string_begin + (sname - 'A') * STRING_SIZE;
      uint8_t i = 0;
      while(*src != NL && *src != CR && *src != '\0' && i < STRING_SIZE - 1) {
        unsigned char c = *src++;
        if(c >= 'a' && c <= 'z') c -= 32;
        dest[i++] = c;
      }
      dest[i] = '\0';
      txtpos = saved_txtpos;
      goto run_next_statement;
    }

    var = *txtpos;
    txtpos++;
    ignore_blanks();
    if(!at_eol()) goto qwhat;

    saved_txtpos = txtpos;

    // Read a line of user input into the scratch buffer
    if(!getln('?', input_buf, true, 0)) goto do_break;
    txtpos = input_buf;  // reset to start of input

    // A plain number that comes out with the wrong sign didn't fit in 16 bits
    bool plain = true;
    for(unsigned char *p = input_buf + (*input_buf == '-'); *p != NL; p++)
      if(*p < '0' || *p > '9') plain = false;

    expression_error = 0;
    value = expression();
    ignore_blanks();
    if(plain && value != 0 && (value < 0) != (*input_buf == '-')) fail(ERR_BIG);
    if(*txtpos != NL) fail(ERR_SYNTAX);
    if(expression_error) {
      if(expression_error != ERR_BIG) expression_error = ERR_NUMBER;
      print_error();
      printmsg(tryagainmsg);
      expression_error = 0;
      txtpos = stmt;
      goto input;
    }

    ((short int *)variables_begin)[var - 'A'] = value;
    txtpos = saved_txtpos;
    goto run_next_statement;
  }

forloop:
  {
    unsigned char var;
    short int initial, step, terminal;
    ignore_blanks();
    if(*txtpos < 'A' || *txtpos > 'Z')
      goto qwhat;
    var = *txtpos;
    txtpos++;
    ignore_blanks();
    if(*txtpos != '=')
      goto qwhat;
    txtpos++;
    ignore_blanks();

    expression_error = 0;
    initial = expression();
    if(expression_error)
      goto qwhat;

    scantable(to_tab);
    if(table_index != 0)
      goto qwhat;

    terminal = expression();
    if(expression_error)
      goto qwhat;

    scantable(step_tab);
    if(table_index == 0)
    {
      step = expression();
      if(expression_error)
        goto qwhat;
    }
    else
      step = 1;
    ignore_blanks();
    if(!at_eol()) goto qwhat;


    if(!expression_error && (*txtpos == NL || *txtpos == ':'))
    {
      struct stack_for_frame *f;
      unwind_loop(STACK_FOR_FLAG, var, NULL);
      if(sp1 - sizeof(struct stack_for_frame) < stack_limit)
        FAIL(ERR_NEST);

      sp1 -= sizeof(struct stack_for_frame);
      f = (struct stack_for_frame *)sp1;
      ((short int *)variables_begin)[var-'A'] = initial;
      f->frame_type = STACK_FOR_FLAG;
      f->for_var = var;
      f->terminal = terminal;
      f->step     = step;
      f->txtpos   = txtpos;
      f->current_line = current_line;
      goto run_next_statement;
    }
  }
  goto qwhat;

gosub:
  expression_error = 0;
  linenum = expression();
  if(!expression_error && at_eol())
  {
    struct stack_gosub_frame *f;
    start = findline_exact();
    if(start == NULL) FAIL(ERR_NOLINE);
    if(sp1 - sizeof(struct stack_gosub_frame) < stack_limit)
      FAIL(ERR_NEST);

    sp1 -= sizeof(struct stack_gosub_frame);
    f = (struct stack_gosub_frame *)sp1;
    f->frame_type = STACK_GOSUB_FLAG;
    f->txtpos = txtpos;
    f->current_line = current_line;
    current_line = start;
    goto execline;
  }
  goto qwhat;

next:
  // NEXT [var] - without a variable it closes the innermost loop
  nextVar = 0;
  if(!at_eol()) {
    if(*txtpos < 'A' || *txtpos > 'Z')
      goto qwhat;
    nextVar = *txtpos++;
    if(!at_eol())
      goto qwhat;
  }

gosub_return:
  // Now walk up the stack frames and find the frame we want, if present
  tempsp = sp1;
  while(tempsp < program+sizeof(program)-1)
  {
    switch(tempsp[0])
    {
    case STACK_GOSUB_FLAG:
      if(table_index == KW_RETURN)
      {
        struct stack_gosub_frame *f = (struct stack_gosub_frame *)tempsp;
        current_line	= f->current_line;
        txtpos			= f->txtpos;
        sp1 = tempsp + sizeof(struct stack_gosub_frame);  // also drops loops left open in the subroutine
        goto run_next_statement;
      }
      // This is not the loop you are looking for... so Walk back up the stack
      tempsp += sizeof(struct stack_gosub_frame);
      break;
    case STACK_FOR_FLAG:
      // Flag, Var, Final, Step
      if(table_index == KW_NEXT)
      {
        struct stack_for_frame *f = (struct stack_for_frame *)tempsp;
        // Is the the variable we are looking for?
        if(nextVar == 0 || nextVar == (unsigned char)f->for_var)
        {
          short int *varaddr = ((short int *)variables_begin) + f->for_var - 'A';
          long stepped = (long)*varaddr + f->step;  // long: a limit near 32767 must not wrap
          *varaddr = (short int)stepped;
          // Use a different test depending on the sign of the step increment
          if((f->step > 0 && stepped <= f->terminal) || (f->step < 0 && stepped >= f->terminal))
          {
            // We have to loop so don't pop the stack
            txtpos = f->txtpos;
            current_line = f->current_line;
            goto run_next_statement;
          }
          // We've run to the end of the loop. drop out of the loop, popping the stack
          sp1 = tempsp + sizeof(struct stack_for_frame);
          goto run_next_statement;
        }
      }
      // This is not the loop you are looking for... so Walk back up the stack
      tempsp += sizeof(struct stack_for_frame);
      break;
    case STACK_WHILE_FLAG:
      tempsp += sizeof(struct stack_while_frame);
      break;
    default:
      goto warmstart;
    }
  }
  // Didn't find the frame we've been looking for
  FAIL(table_index == KW_RETURN ? ERR_RETURN : ERR_NEXT);

assignment:
  {
    if(*txtpos < 'A' || *txtpos > 'Z')
      goto qwhat;
    if(txtpos[1] >= 'A' && txtpos[1] <= 'Z')   // variables have one letter
      FAIL(ERR_COMMAND);

    // String assignment: A$ = string expression
    if(txtpos[1] == '$') {
      unsigned char sname = txtpos[0]; txtpos += 2;
      ignore_blanks();
      if(*txtpos != '=') goto qwhat;
      txtpos++; ignore_blanks();
      if(!str_assign(string_begin + (sname - 'A') * STRING_SIZE)) goto qwhat;
      goto run_next_statement;
    }

    short int value;
    short int *var;
    {
      unsigned char vname = *txtpos++;
      ignore_blanks();
      if(*txtpos == '(') {
        // array element write: A(idx) = value
        txtpos++;
        expression_error = 0;
        short int idx = expression();
        if(expression_error) goto qwhat;
        if(*txtpos != ')') goto qwhat;
        txtpos++;
        ignore_blanks();
        var = array_ptr(vname, idx);
        if(!var) goto qwhat;
      } else {
        var = (short int *)variables_begin + vname - 'A';
      }
    }
    if(*txtpos != '=') goto qwhat;
    txtpos++;
    ignore_blanks();
    expression_error = 0;
    value = expression();
    if(expression_error) goto qwhat;
    if(!at_eol()) goto qwhat;
    *var = value;
  }
  goto run_next_statement;
poke:
  {
    short int value;
    unsigned short address;   // offset into program[], same as PEEK and DUMP

    // Work out where to put it
    expression_error = 0;
    value = expression();
    if(expression_error)
      goto qwhat;
    address = (unsigned short)value;
    if(address >= kRamSize) FAIL(ERR_VALUE);

    // check for a comma
    ignore_blanks();
    if (*txtpos != ',')
      goto qwhat;
    txtpos++;
    ignore_blanks();

    // Now get the value to assign
    expression_error = 0;
    value = expression();
    if(expression_error)
      goto qwhat;
    if(!at_eol()) goto qwhat;
    program[address] = (unsigned char)value;
  }
  goto run_next_statement;

list:
  {
    LINENUM end_linenum = 0xFFFF;
    linenum = testnum();      // start line; 0 = from beginning
    ignore_blanks();
    if(*txtpos == ',') {      // optional ", end_line"
      txtpos++;
      LINENUM n = testnum();
      if(n != 0) end_linenum = n;
    }
    if(*txtpos != NL)
      goto qwhat;
    list_line = findline();
    while(list_line != program_end) {
      if(((LINENUM *)list_line)[0] > end_linenum) break;
      if(breakcheck()) goto do_break;
      printline();
    }
  }
  goto warmstart;

print:
  // If we have an empty list then just put out a NL
  if(at_eol())
  {
    line_terminator();
    goto run_next_statement;
  }

  while(1)
  {
    ignore_blanks();
    if(at_string())
    {
      if(!str_print()) goto qwhat;
    }
    else if(txtpos[0] == TOK_FUNC + FUNC_CHR && txtpos[1] == '(')
    {
      // CHR(n) in PRINT outputs the character, not the number
      short int e;
      txtpos += 2;
      expression_error = 0;
      e = expression();
      if(expression_error) goto qwhat;
      if(*txtpos != ')') goto qwhat;
      txtpos++;
      outchar((unsigned char)e);
    }
    else
    {
      short int e;
      expression_error = 0;
      e = expression();
      if(expression_error)
        goto qwhat;
      printnum(e);
    }

    // Separator: comma (continue), semicolon (concatenate), NL/colon/ELSE (end)
    ignore_blanks();
    if(*txtpos == ',')
      txtpos++;  // skip comma, loop for next item
    else if(*txtpos == ';')
    {
      txtpos++;
      if(at_eol())
        break;  // end of print, no trailing newline
      // else continue looping — items are concatenated with no separator
    }
    else if(*txtpos == NL || *txtpos == ':')
    {
      line_terminator();
      break;
    }
    else if(at_eol())  // ELSE keyword follows — true branch of IF completed
    {
      line_terminator();
      break;
    }
    else
      goto qwhat;
  }
  goto run_next_statement;

mem:
  // memory free
  printnum(arrays_top-program_end);
  printmsg(memorymsg);
#ifdef ENABLE_EEPROM
  {
    refresh_ecard();
    printnum(use_ecard ? 8192 : (E2END + 1));
    printmsgNoNL(ee_bytesMsg);
    line_terminator();
    uint8_t sc = ee_slot_count();
    int ss = ee_slot_size(sc);
    printnum(sc); printmsgNoNL(ee_slotsMsg); printnum(ss); printmsgNoNL(ee_eachMsg);
    line_terminator();
    int used_count = 0;
    for (int s = 0; s < sc; s++) if (ee_slot_used(s, ss) > 0) used_count++;
    printnum(used_count); outchar('/'); printnum(sc); printmsgNoNL(ee_usedMsg);
    line_terminator();
  }
#endif /* ENABLE_EEPROM */
  goto run_next_statement;

dump:
  {
    // DUMP addr, count  — hex dump of program[] at byte offset addr for count bytes.
    // Uses same addressing as PEEK: offset 0 = first byte of program[].
    expression_error = 0;
    unsigned int addr = (unsigned int)expression();
    if(expression_error) goto qwhat;
    ignore_blanks();
    if(*txtpos != ',') goto qwhat;
    txtpos++;
    ignore_blanks();
    expression_error = 0;
    unsigned int count = (unsigned int)expression();
    if(expression_error || count == 0) FAIL(ERR_VALUE);
    if(!at_eol()) goto qwhat;

    if(addr >= (unsigned int)kRamSize) goto run_next_statement;
    if(addr + count > (unsigned int)kRamSize) count = kRamSize - addr;

    line_terminator();
    for(unsigned int i = 0; i < count; i++) {
      if(i % 8 == 0) {
        if(i > 0) line_terminator();
        if(breakcheck()) goto do_break;
        printHex4(addr + i);
        outchar(':');
      }
      outchar(' ');
      printHex2(program[addr + i]);
    }
    line_terminator();
  }
  goto run_next_statement;


  /*************************************************/

awrite: // AWRITE <pin>,val
dwrite:
  {
    short int pinNo;
    short int value;
    unsigned char *txtposBak;

    // Get the pin number
    expression_error = 0;
    pinNo = expression();
    if(expression_error)
      goto qwhat;

    // check for a comma
    ignore_blanks();
    if (*txtpos != ',')
      goto qwhat;
    txtpos++;
    ignore_blanks();


    txtposBak = txtpos;
    scantable(highlow_tab);
    if(table_index != HIGHLOW_UNKNOWN)
    {
      if( table_index <= HIGHLOW_HIGH ) {
        value = 1;
      }
      else {
        value = 0;
      }
    }
    else {

      // and the value (numerical)
      expression_error = 0;
      value = expression();
      if(expression_error)
        goto qwhat;
    }
    pinMode( pinNo, OUTPUT );
    if( isDigital ) {
      digitalWrite( pinNo, value );
    }
    else {
      analogWrite( pinNo, value );
    }
  }
  goto run_next_statement;

  /*************************************************/
files:
  // display a listing of files on the device.
  // version 1: no support for subdirectories

#ifdef ENABLE_FILEIO
    cmd_Files();
  if(expression_error) goto report;
  goto warmstart;
#else
  FAIL(ERR_FEATURE);
#endif // ENABLE_FILEIO


load:
#ifdef ENABLE_FILEIO
  {
    char *filename = filenameWord();
    if(filename == NULL)
      FAIL(ERR_NAME);
    if(!initSD())
      goto report;
    // Only drop the current program once we know there is one to replace it
    if(!SD.exists(filename) || !(fp = SD.open(filename)))
      FAIL(ERR_FILE);
    clear_program();
    runAfterLoad = chainRun;
    inStream = kStreamFile;   // the prompt now reads its lines from the file
    inhibitOutput = true;
  }
  goto warmstart;
#else // ENABLE_FILEIO
  FAIL(ERR_FEATURE);
#endif // ENABLE_FILEIO


save:
  // save from memory out to a file
#ifdef ENABLE_FILEIO
  {
    char *filename = filenameWord();
    if(filename == NULL)
      FAIL(ERR_NAME);
    if(!initSD())
      goto report;

    if( SD.exists( filename ))
      SD.remove( filename );

    fp = SD.open( filename, FILE_WRITE );
    if(!fp)
      FAIL(ERR_WRITE);
    outStream = kStreamFile;

    list_line = program_start;
    while(list_line != program_end)
      printline();

    outStream = kStreamSerial;
    fp.close();
    goto warmstart;
  }
#else // ENABLE_FILEIO
  FAIL(ERR_FEATURE);
#endif // ENABLE_FILEIO

rseed:
  {
    short int value;
    expression_error = 0;
    value = expression();
    if(expression_error)
      goto qwhat;

    randomSeed( value );
    goto run_next_statement;
  }

#ifdef ENABLE_TONES
tonestop:
  TV.noTone();
  goto run_next_statement;

tonegen:
  {
    // TONE freq, duration
    // if either are 0, tones turned off
    short int freq;
    short int duration;

    //Get the frequency
    expression_error = 0;
    freq = expression();
    if(expression_error)
      goto qwhat;

    ignore_blanks();
    if (*txtpos != ',')
      goto qwhat;
    txtpos++;
    ignore_blanks();


    //Get the duration
    expression_error = 0;
    duration = expression();
    if(expression_error)
      goto qwhat;

    if( freq == 0 || duration == 0 )
      TV.noTone();            // TONEW 0,ms is a rest
    else
      TV.tone( freq, duration );
    if( alsoWait ) {
      if( wait_ms( duration )) goto do_break;
      TV.noTone();
    }
    goto run_next_statement;
  }
#endif /* ENABLE_TONES */

cls:
  TV.clear_screen();
  g_cur_x = 0; g_cur_y = 0;
  goto run_next_statement;

locate:
  {
    // LOCATE row, col  (0-indexed character positions)
    short int row, col;
    expression_error = 0;
    row = expression();
    if(expression_error) goto qwhat;
    ignore_blanks();
    if(*txtpos != ',') goto qwhat;
    txtpos++;
    ignore_blanks();
    expression_error = 0;
    col = expression();
    if(expression_error) goto qwhat;
    if(!at_eol()) goto qwhat;
    // Keep the cursor on screen: TVout doesn't check, and would write past the framebuffer
    row = constrain(row, 0, TV.vres() / FONT_H - 1);
    col = constrain(col, 0, TV.hres() / FONT_W - 1);
    TV.set_cursor(col * FONT_W, row * FONT_H);
    g_cur_x = (uint8_t)(col * FONT_W);
    g_cur_y = (uint8_t)(row * FONT_H);
    goto run_next_statement;
  }

do_pixel:
  {
    // PIXEL x, y [, color]  — color: 0=off 1=on 2=invert (default 1)
    short int x, y, c;
    expression_error = 0;
    x = expression(); if(expression_error) goto qwhat;
    ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
    y = expression(); if(expression_error) goto qwhat;
    ignore_blanks();
    c = 1;
    if(*txtpos == ',') { txtpos++; c = expression(); if(expression_error) goto qwhat; }
    if(!at_eol()) goto qwhat;
    gfx_pixel(x, y, (char)c);
  }
  goto run_next_statement;

do_line:
  {
    // LINE x0, y0, x1, y1 [, color]
    short int x0, y0, x1, y1, c;
    expression_error = 0;
    x0 = expression(); if(expression_error) goto qwhat;
    ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
    y0 = expression(); if(expression_error) goto qwhat;
    ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
    x1 = expression(); if(expression_error) goto qwhat;
    ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
    y1 = expression(); if(expression_error) goto qwhat;
    ignore_blanks();
    c = 1;
    if(*txtpos == ',') { txtpos++; c = expression(); if(expression_error) goto qwhat; }
    if(!at_eol()) goto qwhat;
    gfx_line(x0, y0, x1, y1, (char)c);
  }
  goto run_next_statement;

do_box:
  {
    // BOX x, y, w, h [, color]  — w/h are width and height, not a corner
    short int x, y, w, h, c;
    expression_error = 0;
    x = expression(); if(expression_error) goto qwhat;
    ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
    y = expression(); if(expression_error) goto qwhat;
    ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
    w = expression(); if(expression_error) goto qwhat;
    ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
    h = expression(); if(expression_error) goto qwhat;
    ignore_blanks();
    c = 1;
    if(*txtpos == ',') { txtpos++; c = expression(); if(expression_error) goto qwhat; }
    if(!at_eol()) goto qwhat;
    long x1 = (long)x + w, y1 = (long)y + h;
    gfx_line(x,  y,  x1, y,  (char)c);
    gfx_line(x,  y,  x,  y1, (char)c);
    gfx_line(x1, y,  x1, y1, (char)c);
    gfx_line(x,  y1, x1, y1, (char)c);
  }
  goto run_next_statement;

do_circle:
  {
    // CIRCLE x, y, r [, color]
    short int x, y, r, c;
    expression_error = 0;
    x = expression(); if(expression_error) goto qwhat;
    ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
    y = expression(); if(expression_error) goto qwhat;
    ignore_blanks(); if(*txtpos != ',') goto qwhat; txtpos++;
    r = expression(); if(expression_error) goto qwhat;
    ignore_blanks();
    c = 1;
    if(*txtpos == ',') { txtpos++; c = expression(); if(expression_error) goto qwhat; }
    if(!at_eol()) goto qwhat;
    gfx_circle(x, y, r, (char)c);
  }
  goto run_next_statement;

dim_stmt:
  {
    // DIM name(size)  — allocates a 1-D integer array of 'size' elements (0-indexed).
    // Data is carved downward from arrays_top (just below variables_begin).
    // Re-DIM with the same name and size zeros the array in place; different size = error.
    ignore_blanks();
    if(*txtpos < 'A' || *txtpos > 'Z') goto qwhat;
    unsigned char arr_name = *txtpos++;
    ignore_blanks();
    if(*txtpos != '(') goto qwhat;
    txtpos++;
    expression_error = 0;
    short int arr_size = expression();
    if(expression_error || arr_size <= 0) FAIL(ERR_VALUE);
    if(*txtpos != ')') goto qwhat;
    txtpos++;
    if(!at_eol()) goto qwhat;

    // Check for existing array with the same name
    for(uint8_t i = 0; i < num_arrays; i++) {
      if(array_tab[i].name == arr_name) {
        if(array_tab[i].size != (uint16_t)arr_size) FAIL(ERR_REDIM); // can't resize while running
        unsigned char *p = array_tab[i].data;
        memset(p, 0, (unsigned int)arr_size * 2);
        goto run_next_statement; // already allocated, just cleared
      }
    }

    // New allocation: carve from arrays_top downward
    if(num_arrays >= MAX_ARRAYS) FAIL(ERR_ARRAYS);
    unsigned int bytes = (unsigned int)arr_size * 2;
    if((long)(arrays_top - program_end) < (long)bytes + MIN_FREE) goto qsorry;

    arrays_top -= bytes;
    { unsigned char *p = arrays_top; for(unsigned int j = 0; j < bytes; j++) *p++ = 0; }
    array_tab[num_arrays].name = arr_name;
    array_tab[num_arrays].size = (uint16_t)arr_size;
    array_tab[num_arrays].data = arrays_top;
    num_arrays++;
  }
  goto run_next_statement;

read_stmt:
  {
    while (true) {
      ignore_blanks();
      if (*txtpos < 'A' || *txtpos > 'Z') goto qwhat;

      if (txtpos[1] == '$') {
        // String variable
        unsigned char sname = txtpos[0]; txtpos += 2;
        unsigned char *dest = string_begin + (sname - 'A') * STRING_SIZE;
        if (!data_advance()) FAIL(ERR_NODATA);
        unsigned char *p = data_ptr;
        if (*p == '"' || *p == '\'') {
          unsigned char q = *p++;
          uint8_t i = 0;
          while (*p != q && *p != NL && i < STRING_SIZE - 1) {
            unsigned char c = *p++;
            if (c >= 'a' && c <= 'z') c -= 32;
            dest[i++] = c;
          }
          dest[i] = '\0';
          while (*p != q && *p != NL) p++;    // drop anything past 32 chars
          if (*p == q) p++;
        } else {
          uint8_t i = 0;
          while (*p != ',' && *p != NL && i < STRING_SIZE - 1) {
            unsigned char c = *p++;
            if (c >= 'a' && c <= 'z') c -= 32;
            dest[i++] = c;
          }
          dest[i] = '\0';
          while (*p != ',' && *p != NL) p++;
        }
        data_ptr = p;
      } else {
        // Numeric variable or array element
        unsigned char vname = txtpos[0]; txtpos++;
        short int *var;
        if (*txtpos == '(') {
          txtpos++;
          expression_error = 0;
          short int idx = expression();
          if (expression_error || *txtpos != ')') goto qwhat;
          txtpos++;
          var = array_ptr(vname, idx);
          if (!var) goto qwhat;
        } else {
          var = (short int *)variables_begin + vname - 'A';
        }
        if (!data_advance()) FAIL(ERR_NODATA);
        unsigned char *saved = txtpos;
        txtpos = data_ptr;
        expression_error = 0;
        short int v = expression();
        data_ptr = txtpos;
        txtpos = saved;
        if (expression_error) { expression_error = 0; FAIL(ERR_BADDATA); }
        *var = v;
      }

      ignore_blanks();
      if (*txtpos == ',') txtpos++;
      else break;
    }
    goto run_next_statement;
  }

do_plot:
  {
    // PLOT expr [, xmin, xmax [, ymin, ymax]]
    // Evaluates expr for each screen column with variable X set to the domain value.
    // Default: origin centred on screen, 1 unit per pixel, all four quadrants visible.
    // With xmin/xmax: X is mapped linearly across [xmin..xmax].
    // With ymin/ymax: result is mapped so ymax=screen top, ymin=screen bottom.
    unsigned char *expr_pos;
    unsigned char *stmt_end;

    uint8_t sw = TV.hres();
    uint8_t sh = TV.vres();

    // Default ranges: centred origin, 1 unit/pixel, equal proportions on both axes.
    short int xmin   = -(short int)(sw / 2);
    short int xmax_v = (short int)(sw - 1 - sw / 2);
    short int ymin_v = -(short int)(sh / 2);
    short int ymax_v = (short int)(sh - 1 - sh / 2);

    ignore_blanks();
    expr_pos = txtpos;

    // Dummy-evaluate to advance txtpos past the expression so we can parse
    // any trailing range parameters.  The X value does not matter — runtime
    // errors (division by zero, out-of-bounds) still leave txtpos correctly
    // positioned after the full expression.  Clear expression_error afterwards;
    // the per-column loop handles singularities by skipping that pixel.
    // True syntax errors are caught by the parameter-parsing code below.
    ((short int *)variables_begin)['X' - 'A'] = 0;
    expression_error = 0;
    expression();
    expression_error = 0;

    // Optional: , xmin, xmax
    ignore_blanks();
    if(*txtpos == ',') {
      txtpos++;
      expression_error = 0;
      xmin = expression();
      if(expression_error) goto qwhat;
      ignore_blanks();
      if(*txtpos != ',') goto qwhat;
      txtpos++;
      expression_error = 0;
      xmax_v = expression();
      if(expression_error) goto qwhat;

      // Optional: , ymin, ymax
      ignore_blanks();
      if(*txtpos == ',') {
        txtpos++;
        expression_error = 0;
        ymin_v = expression();
        if(expression_error) goto qwhat;
        ignore_blanks();
        if(*txtpos != ',') goto qwhat;
        txtpos++;
        expression_error = 0;
        ymax_v = expression();
        if(expression_error) goto qwhat;
      }
    }

    if(!at_eol()) goto qwhat;
    stmt_end = txtpos;

    for(int px = 0; px < (int)sw; px++) {
      // long arithmetic to avoid int16 overflow in the scaling multiply
      short int x_val = (short int)((long)xmin + ((long)xmax_v - xmin) * px / (sw - 1));
      ((short int *)variables_begin)['X' - 'A'] = x_val;

      txtpos = expr_pos;
      expression_error = 0;
      short int val = expression();
      if(expression_error) continue;  // skip bad column, don't abort

      long y_range = (long)ymax_v - (long)ymin_v;
      if(y_range == 0) continue;
      long py = ((long)ymax_v - val) * (sh - 1) / y_range;

      if(py >= 0 && py < (int)sh) {
        TV.set_pixel((uint8_t)px, (uint8_t)py, 1);
      }
    }

    txtpos = stmt_end;
  }
  goto run_next_statement;

on_stmt:
  {
    // ON expr GOTO line1 [, line2 ...]
    // ON expr GOSUB line1 [, line2 ...]
    // index 1 = first entry; index <= 0 or > count falls through to next line
    short int idx;
    boolean is_gosub;
    expression_error = 0;
    idx = expression();
    if(expression_error) goto qwhat;

    scantable(keywords);
    if(table_index == KW_GOTO)       is_gosub = false;
    else if(table_index == KW_GOSUB) is_gosub = true;
    else goto qwhat;

    if(idx <= 0) goto execnextline;

    while(1) {
      ignore_blanks();
      linenum = testnum();
      if(linenum == 0) goto qwhat; // missing or invalid line number
      idx--;
      if(idx == 0) {
        start = findline_exact();
        if(start == NULL) FAIL(ERR_NOLINE);
        if(is_gosub) {
          struct stack_gosub_frame *f;
          if(sp1 - sizeof(struct stack_gosub_frame) < stack_limit)
            FAIL(ERR_NEST);
          sp1 -= sizeof(struct stack_gosub_frame);
          f = (struct stack_gosub_frame *)sp1;
          f->frame_type = STACK_GOSUB_FLAG;
          while(!at_eol()) txtpos++; // RETURN continues after the line list
          f->txtpos = txtpos;
          f->current_line = current_line;
        }
        current_line = start;
        goto execline;
      }
      ignore_blanks();
      if(*txtpos != ',') goto execnextline; // fewer entries than index — fall through
      txtpos++;
    }
  }

while_stmt:
  {
    // WHILE expr — loop while expr is non-zero
    // txtpos already points at the condition (scantable consumed "WHILE ")
    unsigned char *cond_pos = txtpos; // save before expression() advances it
    short int cond;
    expression_error = 0;
    cond = expression();
    if(expression_error) goto qwhat;

    if(!at_eol()) goto qwhat;

    if(cond != 0) {
      // condition true: push frame and run the body
      struct stack_while_frame *f;
      unwind_loop(STACK_WHILE_FLAG, 0, cond_pos);
      if(sp1 - sizeof(struct stack_while_frame) < stack_limit)
        FAIL(ERR_NEST);
      sp1 -= sizeof(struct stack_while_frame);
      f = (struct stack_while_frame *)sp1;
      f->frame_type = STACK_WHILE_FLAG;
      f->current_line = current_line;
      f->txtpos = cond_pos; // WEND re-evaluates from here
      goto run_next_statement;
    }

    // condition false: continue after the matching WEND, respecting nesting
    start = current_line;
    if(!skip_to_wend()) {
      current_line = start; // report the WHILE line
      FAIL(ERR_WHILE);
    }
    goto run_next_statement;
  }

wend_stmt:
  {
    // Walk the stack for the nearest WHILE frame
    unsigned char *saved_line = current_line;
    unsigned char *saved_pos = txtpos;
    tempsp = sp1;
    while(tempsp < program + sizeof(program) - 1) {
      switch(tempsp[0]) {
      case STACK_WHILE_FLAG:
        {
          struct stack_while_frame *f = (struct stack_while_frame *)tempsp;
          current_line = f->current_line;
          txtpos = f->txtpos;
          expression_error = 0;
          short int cond = expression();
          if(expression_error) goto qwhat;
          if(cond != 0)
            goto run_next_statement; // still true: carry on after the condition
          // false: exit loop and continue after WEND
          sp1 = tempsp + sizeof(struct stack_while_frame);
          current_line = saved_line;
          txtpos = saved_pos;
          goto run_next_statement;
        }
      case STACK_FOR_FLAG:
        tempsp += sizeof(struct stack_for_frame);
        break;
      case STACK_GOSUB_FLAG:
        tempsp += sizeof(struct stack_gosub_frame);
        break;
      default:
        goto warmstart;
      }
    }
    FAIL(ERR_WEND);
  }

help_menu:
  {
    static const char hp0[] PROGMEM =
      "== QUICK GUIDE ============\n"
      "Store lines with a number:\n"
      "  10 PRINT \"HELLO\"\n"
      "  20 GOTO 10\n"
      "Type RUN to execute.\n"
      "No number = direct mode:\n"
      "  PRINT 2+2    -> 4\n"
      "  A=5: PRINT A -> 5\n"
      "Variables A-Z (integers).\n"
      "LIST / NEW / RUN\n"
      "SAVE stores. LOAD retrieves.";
    static const char hp1[] PROGMEM =
      "== PROGRAM COMMANDS =======\n"
      "NEW          clear program\n"
      "RUN [line]   execute\n"
      "LIST [s[,e]] show lines\n"
      "EDIT n       change line n\n"
      "ESAVE/ELOAD/EPARTITION/EFORMAT\n"
      "SAVE/LOAD f  SD card I/O\n"
      "CHAIN f      load f and run it\n"
      "STOP / END   halt\n"
      "BYE          system reset\n"
      "MEM          free memory\n"
      "FILES        SD card listing\n"
      "DEMOS        built-in demos\n"
      "WORDPRO      word processor\n"
      "SHEET        spreadsheet\n"
      "SETTINGS     user settings\n"
      "HELP         this guide";
    static const char hp2[] PROGMEM =
      "== FLOW CONTROL ===========\n"
      "GOTO line\n"
      "GOSUB line   /   RETURN\n"
      "IF cond THEN stmt\n"
      "IF cond THEN s1 ELSE s2\n"
      "FOR v=s TO e [STEP n]\n"
      "  <body>\n"
      "NEXT [v]\n"
      "WHILE cond\n"
      "  <body>\n"
      "WEND\n"
      "ON expr GOTO l1[,l2,...]\n"
      "ON expr GOSUB l1[,l2,...]\n"
      "REM comment";
    static const char hp3[] PROGMEM =
      "== VARIABLES & I/O ========\n"
      "LET v=expr  (LET optional)\n"
      "DIM A(n)    declare array\n"
      "A(i)=v      assign element\n"
      "A$=\"str\"  string variable\n"
      "A$=B$+\"X\" join (32 chars max)\n"
      "LEFT$(A$,n)  RIGHT$(A$,n)\n"
      "MID$(A$,from[,n])  from 1\n"
      "CHR$(n) STR$(n) make a string\n"
      "LEN(A$) ASC(A$) VAL(A$)\n"
      "INPUT [prompt,] var / A$\n"
      "PRINT expr[;expr;...] / ?\n"
      "CHR(n)   char by ASCII code\n"
      "INKEY()  next key or 0\n"
      "  UP 11 DOWN 10 LEFT 29 RIGHT 28\n"
      "SCRW() / SCRH()  screen size\n"
      "ABS(n) RND(n) SQR(n) RSEED n\n"
      "SIN(d) COS(d)  deg, -100..100\n"
      "PEEK(a) / POKE a,val\n"
      "DUMP a,n  hex dump n bytes\n"
      "DATA v[,v,...]  embed values\n"
      "READ v[,v,...]  consume DATA\n"
      "RESTORE  reset DATA pointer";
    static const char hp4[] PROGMEM =
      "== DISPLAY & SOUND ========\n"
      "CLS           clear screen\n"
      "LOCATE row,col  set cursor\n"
      "PIXEL x,y [,v]\n"
      "LINE x1,y1,x2,y2 [,v]\n"
      "BOX  x,y,w,h [,v]\n"
      "CIRCLE x,y,r [,v]\n"
      "PLOT expr [,xmn,xmx[,ymn,ymx]]\n"
      "v: 1=white  0=black  2=xor\n"
      "Pixel coords are 0-based.\n"
      "\n"
      "TONE f,ms    start tone\n"
      "TONEW f,ms   play & wait\n"
      "NOTONE       stop tone";
    static const char hp5[] PROGMEM =
      "== SPRITES & EEPROM =======\n"
      "SDEF n,hex8  define sprite\n"
      "  (hex8: 8 hex byte pairs)\n"
      "SPRITE n,x,y [,v]\n"
      "  v:1=show  0=hide  2=flip\n"
      "SEDIT  sprite bitmap editor\n"
      "\n"
      "EPARTITION [n]  set n slots\n"
      "EFORMAT [n]     erase all/slot n\n"
      "ESAVE [n]       save to slot n\n"
      "ELOAD [n]       load slot n\n"
      "ECHAIN [n]      load & run slot n\n"
      "ELIST           slot directory\n"
      "ELIST n         list slot n\n"
      "Pin9: H=ext(8KB) L=int(4KB)";
    static const char * const help_pages[] PROGMEM = {
      hp0, hp1, hp2, hp3, hp4, hp5
    };
    const uint8_t N_PAGES = 6;

    TV.clear_screen();
    g_cur_x = 0; g_cur_y = 0;
    uint8_t pg = 0;

    while (true) {
      TV.clear_screen();
      TV.set_cursor(0, 0);
      tv_print_pgm_upper((const char *)pgm_read_word(&help_pages[pg]));

      uint8_t fy = TV.vres() - 2 * (uint8_t)FONT_H;
      TV.set_cursor(0, fy);
      TV.print("SPC/S:NEXT  W:PREV  ESC:EXIT");
      TV.set_cursor(0, fy + FONT_H);
      TV.print("PAGE ");
      TV.print((int)(pg + 1));
      TV.print(" OF ");
      TV.print((int)N_PAGES);

      while (!keyboard.available());
      int k = kb_read();

      if      (k == ' ' || k == CR || k == 's' || k == 'S' || k == NL)
        pg = (pg + 1 >= N_PAGES) ? 0 : pg + 1;
      else if (k == 'w' || k == 'W' || k == 'b' || k == 'B' || k == KEY_UP)
        pg = (pg == 0) ? N_PAGES - 1 : pg - 1;
      else if (k == KEY_ESC) {
        TV.clear_screen();
        g_cur_x = 0; g_cur_y = 0;
        goto warmstart;
      }
    }
  }

settings_menu:
  {
    static const char sm_fn0[] PROGMEM = "font4x6 ";
    static const char sm_fn1[] PROGMEM = "font6x8 ";
    static const char sm_fn2[] PROGMEM = "font8x8 ";
    static const char sm_fn3[] PROGMEM = "8x8ext  ";
    static const char * const sm_fonts[] PROGMEM = { sm_fn0, sm_fn1, sm_fn2, sm_fn3 };
    static const char sm_bl0[] PROGMEM = "250ms ";
    static const char sm_bl1[] PROGMEM = "500ms ";
    static const char sm_bl2[] PROGMEM = "1000ms";
    static const char sm_bl3[] PROGMEM = "off   ";
    static const char * const sm_blinks[] PROGMEM = { sm_bl0, sm_bl1, sm_bl2, sm_bl3 };
    static const char sm_cur0[] PROGMEM = "UNDER ";
    static const char sm_cur1[] PROGMEM = "BLOCK ";
    static const char sm_cur2[] PROGMEM = "BAR   ";
    static const char * const sm_cursors[] PROGMEM = { sm_cur0, sm_cur1, sm_cur2 };

    TV.clear_screen();
    g_cur_x = 0; g_cur_y = 0;

    settings_t tmp = g_settings;
    uint8_t sel = 0;  // 0=Font 1=Blink 2=Cursor 3=Autorun 4=Beep 5=Logo 6=H-start 7=V-start

    while (true) {
      const char *nm;

      TV.set_cursor(0, 0);
      TV.print("    SETTINGS");
      TV.set_cursor(0, FONT_H);
      TV.print("------------------------------");

      TV.set_cursor(0, 2 * FONT_H);
      TV.print(sel == 0 ? "> FONT:    " : "  FONT:    ");
      nm = (const char *)pgm_read_word(&sm_fonts[tmp.font]);
      tv_print_pgm_upper(nm);

      TV.set_cursor(0, 3 * FONT_H);
      TV.print(sel == 1 ? "> BLINK:   " : "  BLINK:   ");
      nm = (const char *)pgm_read_word(&sm_blinks[tmp.blink]);
      tv_print_pgm_upper(nm);

      TV.set_cursor(0, 4 * FONT_H);
      TV.print(sel == 2 ? "> CURSOR:  " : "  CURSOR:  ");
      nm = (const char *)pgm_read_word(&sm_cursors[tmp.cursor]);
      tv_print_pgm_upper(nm);

      TV.set_cursor(0, 5 * FONT_H);
      TV.print(sel == 3 ? "> AUTORUN: " : "  AUTORUN: ");
      TV.print((tmp.flags & SETTINGS_FLAG_AUTORUN)   ? "ON " : "OFF");

      TV.set_cursor(0, 6 * FONT_H);
      TV.print(sel == 4 ? "> BEEP:    " : "  BEEP:    ");
      TV.print((tmp.flags & SETTINGS_FLAG_BOOT_BEEP) ? "ON " : "OFF");

      TV.set_cursor(0, 7 * FONT_H);
      TV.print(sel == 5 ? "> LOGO:    " : "  LOGO:    ");
      TV.print((tmp.flags & SETTINGS_FLAG_LOGO)      ? "ON " : "OFF");

      TV.set_cursor(0, 8 * FONT_H);
      TV.print(sel == 6 ? "> H-START: " : "  H-START: ");
      TV.print((int)tmp.h_start); TV.print("  ");

      TV.set_cursor(0, 9 * FONT_H);
      TV.print(sel == 7 ? "> V-START: " : "  V-START: ");
      TV.print((int)tmp.v_start); TV.print("  ");

      TV.set_cursor(0, 10 * FONT_H);
      TV.print("------------------------------");
      TV.set_cursor(0, 11 * FONT_H);
      TV.print("W/S:MOVE  SPC:CHANGE");
      TV.set_cursor(0, 12 * FONT_H);
      TV.print("A/D:NUDGE  ESC:SAVE&EXIT");

      while (!keyboard.available());
      int k = kb_read();

      if      (k == 'w' || k == 'W' || k == KEY_UP) { if (sel > 0) sel--; }
      else if (k == 's' || k == 'S' || k == NL)      { if (sel < 7) sel++; }
      else if (k == ' ') {
        if      (sel == 0) tmp.font   = (tmp.font   + 1) & 3;
        else if (sel == 1) tmp.blink  = (tmp.blink  + 1) & 3;
        else if (sel == 2) tmp.cursor = (tmp.cursor  + 1) % 3;
        else if (sel == 3) tmp.flags ^= SETTINGS_FLAG_AUTORUN;
        else if (sel == 4) tmp.flags ^= SETTINGS_FLAG_BOOT_BEEP;
        else if (sel == 5) tmp.flags ^= SETTINGS_FLAG_LOGO;
      }
      else if (k == 'a' || k == 'A') {
        if      (sel == 6 && tmp.h_start > 8)  tmp.h_start--;
        else if (sel == 7 && tmp.v_start > 10) tmp.v_start--;
      }
      else if (k == 'd' || k == 'D') {
        if      (sel == 6 && tmp.h_start < 20) tmp.h_start++;
        else if (sel == 7 && tmp.v_start < 80) tmp.v_start++;
      }
      else if (k == CR || k == KEY_ESC) {
        g_settings = tmp;
        settings_save();
        settings_apply();
        TV.clear_screen();
        g_cur_x = 0; g_cur_y = 0;
        goto warmstart;
      }
    }
  }

demos_menu:
  {
    TV.clear_screen();
    TV.select_font(DISPLAY_FONT);
    g_cur_x = 0; g_cur_y = 0;

    uint8_t demos_sel = 0;
    while(true) {
      TV.set_cursor(0, 0);
      TV.print("  BUILT-IN DEMOS");
      TV.set_cursor(0, FONT_H);
      TV.print("W/S:MOVE  ENTER:RUN  ESC:EXIT");
      TV.set_cursor(0, 2 * FONT_H);
      TV.print("------------------------------");

      for(uint8_t di = 0; di < NUM_DEMOS; di++) {
        TV.set_cursor(0, (di + 3) * FONT_H);
        TV.print(di == demos_sel ? "> " : "  ");
        tv_print_pgm_upper((const char *)pgm_read_word(&demo_names[di]));
        TV.print("                ");  // clear line remainder
      }

      while(!keyboard.available());
      int k = kb_read();

      if(k == 'w' || k == 'W' || k == KEY_UP) { if(demos_sel > 0) demos_sel--; }
      else if(k == 's' || k == 'S' || k == NL) { if(demos_sel < NUM_DEMOS - 1) demos_sel++; }
      else if(k == CR) {  // NL is the down arrow
        clear_program();
        inStream = kStreamMemory;
        memPtr = (const char *)pgm_read_word(&demo_progs[demos_sel]);
        inhibitOutput = true;
        runAfterLoad = true;
        goto warmstart;
      }
      else if(k == KEY_ESC) {
        TV.clear_screen();
        g_cur_x = 0; g_cur_y = 0;
        goto warmstart;
      }
    }
  }
}

// returns 1 if the character is valid in a filename
static int isValidFnChar( char c )
{
  if( c >= '0' && c <= '9' ) return 1; // number
  if( c >= 'A' && c <= 'Z' ) return 1; // LETTER
  if( c >= 'a' && c <= 'z' ) return 1; // letter (for completeness)
  if( c == '_' ) return 1;
  if( c == '+' ) return 1;
  if( c == '.' ) return 1;
  if( c == '~' ) return 1;  // Window~1.txt

  return 0;
}

// Copy the (optionally quoted) 8.3 filename at txtpos into a buffer.
// Returns NULL if there isn't one or it is too long.
char * filenameWord(void)
{
  static char name[13];
  uint8_t n = 0;

  // A name typed without quotes may hold keywords (ORBIT.BAS starts with OR),
  // which are tokens by now: spell them out again.
  while( *txtpos != NL && !isValidFnChar( *txtpos ) && !is_token( *txtpos )) txtpos++;
  while( isValidFnChar( *txtpos ) || is_token( *txtpos ))
  {
    if( is_token( *txtpos )) {
      const unsigned char *w = tok_name( *txtpos++ );
      unsigned char c;
      do {
        c = pgm_read_byte( w++ );
        if( n == sizeof(name) - 1 ) return NULL;
        name[n++] = c & 0x7F;
      } while( !(c & 0x80) );
      continue;
    }
    if( n == sizeof(name) - 1 ) return NULL;
    name[n++] = *txtpos++;
  }
  name[n] = '\0';
  return n ? name : NULL;
}

/***************************************************************************/
static void line_terminator(void)
{
  outchar(NL);
  outchar(CR);
}

/***********************************************************/

static void shadow_advance(uint8_t c) {
    uint8_t fw = FONT_W;
    uint8_t fh = FONT_H;
    uint8_t sw = TV.hres();   // pixel width
    uint8_t sh = TV.vres();   // pixel height
    switch(c) {
        case '\0': break;
        case '\n':
            g_cur_x = 0;
            g_cur_y = (g_cur_y + fh < sh) ? g_cur_y + fh : sh - fh;
            break;
        case '\r':
            g_cur_x = 0;
            break;
        case '\b':
            if(g_cur_x >= fw) g_cur_x -= fw;
            break;
        default:
            if(g_cur_x >= sw - fw) {
                g_cur_x = fw;   // wraps: char printed at 0, cursor advances to fw
                g_cur_y = (g_cur_y + fh < sh) ? g_cur_y + fh : sh - fh;
            } else {
                g_cur_x += fw;
            }
            break;
    }
}

// Translate raw PS/2 library keycodes to values the interpreter expects.
// Unrecognised control characters (e.g. Tab, PgUp/PgDn) are
// returned as 0 so callers can silently discard them.
static int kb_read() {
    int k = keyboard.read();
    if (k == PS2_LEFTARROW)  return KEY_LEFT;   // before backspace: they'd share a code
    if (k == PS2_RIGHTARROW) return KEY_RIGHT;
    if (k == 0x7F) k = 0x08;  // PS2 library sends DEL for backspace; interpreter wants CTRLH
    // Keep only: printable ASCII (0x20-0x7E), backspace (0x08), TAB (0x09), NL (0x0A), CR (0x0D),
    // ESC (0x1B), the arrows, and PgUp/PgDn (25/26), which programs can read with INKEY().
    if (k > 0 && k < 0x20 && k != 0x08 && k != TAB && k != 0x0A && k != 0x0D && k != 0x1B && k != KEY_UP
        && k != PS2_PAGEUP && k != PS2_PAGEDOWN)
        k = 0;
    return k;
}

static bool g_keyboard_found = false;

// Bit-bang one byte from host to PS/2 keyboard.
// Must be called before keyboard.begin() hands the pins to the UART.
// PS/2 CLK = PB0 (XCK0), PS/2 DATA = PD0 (RXD0).
static bool ps2_host_send(uint8_t data) {
    uint8_t parity = 1;
    uint16_t t;
    for (uint8_t i = 0; i < 8; i++) if (data & (1 << i)) parity ^= 1;

    cli();

    // Pull CLK low >100 µs to inhibit the keyboard
    DDRB  |=  (1 << PB0); PORTB &= ~(1 << PB0);
    delayMicroseconds(150);

    // Pull DATA low (start bit)
    DDRD  |=  (1 << PD0); PORTD &= ~(1 << PD0);

    // Release CLK — keyboard now drives CLK; weak pull-up keeps line high at idle
    DDRB  &= ~(1 << PB0); PORTB |=  (1 << PB0);

    // Clock out 8 data bits then the parity bit on each falling CLK edge
    for (uint8_t i = 0; i < 9; i++) {
        for (t = 60000; t && !(PINB & (1 << PB0)); t--);  // wait CLK high
        if (!t) goto ps2_abort;
        for (t = 60000; t &&  (PINB & (1 << PB0)); t--);  // wait CLK falling edge
        if (!t) goto ps2_abort;
        uint8_t bit = (i < 8) ? ((data >> i) & 1) : parity;
        if (bit) PORTD |=  (1 << PD0);
        else     PORTD &= ~(1 << PD0);
    }

    // Release DATA for stop bit
    for (t = 60000; t && !(PINB & (1 << PB0)); t--); if (!t) goto ps2_abort;
    for (t = 60000; t &&  (PINB & (1 << PB0)); t--); if (!t) goto ps2_abort;
    DDRD  &= ~(1 << PD0); PORTD |= (1 << PD0);

    // Wait for keyboard ACK (DATA pulled low then released)
    for (t = 60000; t &&  (PIND & (1 << PD0)); t--); if (!t) goto ps2_abort;
    for (t = 60000; t && !(PIND & (1 << PD0)); t--);

    sei();
    return true;

ps2_abort:
    // No keyboard detected — restore pins to inputs with pull-ups and continue booting
    DDRB &= ~(1 << PB0); PORTB |= (1 << PB0);
    DDRD &= ~(1 << PD0); PORTD |= (1 << PD0);
    sei();
    return false;
}

static void boot_splash() {
    TV.clear_screen();

    // Stage 1 — double border (bottom kept clear of CRT overscan region)
    TV.draw_rect(1, 1, 206, 208, WHITE);
    TV.draw_rect(4, 4, 200, 202, WHITE);
    delay(120);

    // Stage 2 — machine name in font8x8
    TV.select_font(font8x8);
    TV.set_cursor(68, 12);   // "AVR BASIC": 9×8=72px, centred
    TV.printPGM(PSTR("AVR BASIC"));
    TV.set_cursor(72, 22);   // "COMPUTER":  8×8=64px, centred
    TV.printPGM(PSTR("COMPUTER"));
    delay(80);

    // Stage 3 — subtitle + first rule
    TV.select_font(font6x8);
    TV.set_cursor(59, 34);   // "1284 BASIC vX.X" = 15×6=90px, centred
    TV.printPGM(PSTR("1284 BASIC " kVersion));
    TV.draw_line(8, 46, 199, 46, WHITE);
    delay(100);

    // Stage 4 — DIP chip body + 10 pins each side
    // Body occupies x=60..147 (88px), y=50..151 (102px)
    TV.draw_rect(60, 50, 88, 102, WHITE);
    for (uint8_t i = 0; i < 10; i++) {
        uint8_t py = 57 + i * 10;
        TV.draw_line( 40, py,  60, py,   WHITE);   // left pin
        TV.draw_line( 40, py-1, 40, py+1, WHITE);  // left tip
        TV.draw_line(148, py, 168, py,   WHITE);   // right pin
        TV.draw_line(168, py-1, 168, py+1, WHITE); // right tip
    }
    delay(180);

    // Stage 5 — internal die structure, pin-1 notch, quadrant labels
    TV.draw_line(60, 101, 147, 101, WHITE);  // horizontal divide
    TV.draw_line(104, 51, 104, 151, WHITE);  // vertical divide
    TV.draw_circle(104, 50, 4, BLACK, BLACK); // pin-1 notch at top centre

    TV.select_font(font4x6);
    TV.set_cursor(75,  72);  TV.printPGM(PSTR("ALU")); // top-left
    TV.set_cursor(119, 72);  TV.printPGM(PSTR("I/O")); // top-right
    TV.set_cursor(75,  123); TV.printPGM(PSTR("RAM")); // bottom-left
    TV.set_cursor(119, 123); TV.printPGM(PSTR("SPI")); // bottom-right
    delay(150);

    // Stage 6 — chip model label + system info
    TV.set_cursor(80, 156);   // "ATMEGA 1284P": 12×4=48px, centred
    TV.printPGM(PSTR("ATMEGA 1284P"));
    TV.draw_line(8, 164, 199, 164, WHITE);

    uint16_t free_bytes = (uint16_t)kRamSize - STACK_SIZE - 27u*VAR_SIZE - 26u*STRING_SIZE;
    TV.set_cursor(20, 170);
    TV.print((int)free_bytes);
    TV.printPGM(PSTR(" BYTES FREE"));

#ifdef ENABLE_EEPROM
    TV.set_cursor(20, 178);
    TV.print((int)(use_ecard ? 8192 : (E2END + 1)));
    TV.printPGM(PSTR(" BYTES EEPROM"));
#endif
    TV.draw_line(8, 188, 199, 188, WHITE);
    delay(100);

    // Stage 7 — blinking footer; wait up to 10 s or any keypress
    unsigned long t0 = millis(), blink_t = millis();
    bool blink_on = true;
    while (!keyboard.available() && millis() - t0 < 10000UL) {
        if (millis() - blink_t >= 500UL) {
            blink_t = millis();
            blink_on = !blink_on;
            TV.set_cursor(70, 195);  // "* PRESS ANY KEY *": 17×4=68px, centred
            TV.printPGM(blink_on ? PSTR("* PRESS ANY KEY *")
                                 : PSTR("                 "));
        }
    }
    if (keyboard.available()) keyboard.read();

    TV.clear_screen();
    TV.select_font(g_font_ptr);  // restore user font
    g_cur_x = 0; g_cur_y = 0;
}

// Print spaces so a line of len characters sits in the middle of the screen.
static void banner_indent(uint8_t len)
{
  uint8_t cols = (uint8_t)(TV.hres() - 1) / FONT_W;
  for (uint8_t n = len < cols ? (cols - len) / 2 : 0; n; n--) outchar(' ');
}

static void banner_line(const unsigned char *msg)
{
  banner_indent(strlen_P((const char *)msg));
  printmsg(msg);
}

static uint8_t num_digits(uint16_t n)
{
  uint8_t d = 1;
  while (n >= 10) { n /= 10; d++; }
  return d;
}

// The power-on banner, in the style of an 80s home computer. Every line is
// centred and fits the narrowest font (font8x8, 25 columns).
static void print_welcome_setup()
{
  static const unsigned char wl_name[]   PROGMEM = "AVR BASIC COMPUTER " kVersion;
  static const unsigned char wl_ram[]    PROGMEM = "16K RAM SYSTEM";
  static const unsigned char wl_free[]   PROGMEM = " BYTES FREE";
  static const unsigned char wl_copy[]   PROGMEM = "(C) 2026 ALEX HIGGINS";
  static const unsigned char wl_credit[] PROGMEM = "BASED ON TINYBASIC PLUS";

  uint8_t cols = (uint8_t)(TV.hres() - 1) / FONT_W;
  uint8_t name_len = strlen_P((const char *)wl_name);

  // "**** AVR BASIC COMPUTER V1.6 ****", with fewer stars if the line is narrow
  uint8_t stars = cols > name_len + 3 ? (cols - name_len - 2) / 2 : 0;
  if (stars > 4) stars = 4;
  g_cur_x = 0; g_cur_y = 0;
  banner_indent(name_len + (stars ? 2 * stars + 2 : 0));
  for (uint8_t n = 0; n < stars; n++) outchar('*');
  if (stars) outchar(' ');
  printmsgNoNL(wl_name);
  if (stars) outchar(' ');
  for (uint8_t n = 0; n < stars; n++) outchar('*');
  line_terminator();
  line_terminator();

  // "16K RAM SYSTEM  5699 BYTES FREE", on two lines if it doesn't fit on one
  uint16_t free_bytes = (uint16_t)kRamSize - STACK_SIZE - 27u*VAR_SIZE - 26u*STRING_SIZE;
  uint8_t ram_len  = strlen_P((const char *)wl_ram);
  uint8_t free_len = num_digits(free_bytes) + strlen_P((const char *)wl_free);
  if (ram_len + 2 + free_len < cols) {
    banner_indent(ram_len + 2 + free_len);
    printmsgNoNL(wl_ram);
    outchar(' '); outchar(' ');
  } else {
    banner_line(wl_ram);
    banner_indent(free_len);
  }
  printnum((int)free_bytes);
  printmsg(wl_free);
  line_terminator();

  banner_line(wl_copy);
  banner_line(wl_credit);
  line_terminator();
}

#ifdef ENABLE_EEPROM
// Re-read Pin 9 and reinitialise the SPI EEPROM if a card is present.
// Called before every EEPROM command so hot-swap works correctly.
static void refresh_ecard() {
  use_ecard = (digitalRead(9) == HIGH);
  if (use_ecard) disk1.setup();
}

static uint8_t ee_read(long addr) {
  return use_ecard ? disk1.read_byte(addr) : EEPROM.read((int)addr);
}
static void ee_write(long addr, uint8_t v) {
  if (use_ecard) disk1.write(addr, v);
  else           EEPROM.update((int)addr, v);  // skips unchanged bytes: faster, less wear
}
// Write n bytes, a 32-byte page at a time, skipping pages that already hold them.
// The memory card writes a whole page in one go; the internal EEPROM a byte at a time.
static void ee_write_block(long addr, const unsigned char *src, uint16_t n) {
  while (n) {
    uint16_t chunk = 32 - (uint16_t)(addr & 31);
    if (chunk > n) chunk = n;
    uint16_t i = 0;
    while (i < chunk && ee_read(addr + i) == src[i]) i++;
    if (i < chunk) {
      if (use_ecard) disk1.write(addr, (byte *)src, (int)chunk);
      else for (i = 0; i < chunk; i++) EEPROM.update((int)(addr + i), src[i]);
    }
    addr += chunk; src += chunk; n -= chunk;
  }
}
// One item of an EWRITE/EREAD list: A() an array, A$ a string, A a number.
// Returns where its bytes are in RAM, or NULL with the error set.
static unsigned char *data_item(uint16_t *len) {
  ignore_blanks();
  if (*txtpos < 'A' || *txtpos > 'Z') { fail(ERR_SYNTAX); return NULL; }
  unsigned char v = *txtpos++;
  if (*txtpos == '$') {
    txtpos++;
    *len = STRING_SIZE;
    return string_begin + (v - 'A') * STRING_SIZE;
  }
  if (*txtpos == '(') {
    txtpos++;
    ignore_blanks();
    if (*txtpos != ')') { fail(ERR_SYNTAX); return NULL; }
    txtpos++;
    for (uint8_t i = 0; i < num_arrays; i++)
      if (array_tab[i].name == v) { *len = array_tab[i].size * 2; return array_tab[i].data; }
    fail(ERR_NODIM);
    return NULL;
  }
  *len = VAR_SIZE;
  return variables_begin + (v - 'A') * VAR_SIZE;
}
static int ee_data_area() {
  return use_ecard ? EE_EXT_DATA : EE_INT_DATA;
}
static uint8_t ee_slot_count() {
  int h = ee_data_area();
  if (ee_read(h) != EE_MAGIC) return 1;
  uint8_t sc = ee_read(h + 1);
  return (sc >= 1) ? sc : 1;
}
static int ee_slot_size(uint8_t sc) {
  return ee_data_area() / sc;
}
// Returns bytes occupied in a slot (0 = empty).
static int ee_slot_used(int slot, int ss) {
  long base = (long)slot * ss;
  uint8_t first = ee_read(base);
  if (first == 0x00 || first == 0xFF) return 0;
  if (first == EE_DATA_MARK) {
    long n = 3 + ee_read(base + 1) + 256L * ee_read(base + 2);
    return n < ss ? (int)n : ss;
  }
  for (int i = 1; i < ss; i++) {
    if (ee_read(base + i) == 0x00) return i;
  }
  return ss;
}
// Count bytes ESAVE would write for the current in-RAM program (including null terminator).
// Line numbers are stored in binary and keywords as tokens; both are saved as text.
static int count_save_bytes() {
  int total = 0;
  unsigned char *line = program_start;
  while (line != program_end) {
    LINENUM n = *((LINENUM *)line);
    int digits = 1;
    LINENUM tmp = n / 10;
    while (tmp) { digits++; tmp /= 10; }
    // record layout: [LINENUM:2][len:1][content bytes][NL]
    int content_len = untoken(line + sizeof(LINENUM) + 1, 0, NULL, NULL);
    total += digits + 1 + content_len + 2;  // num + space + content + NL+CR
    line += line[sizeof(LINENUM)];
  }
  return total + 1;  // +1 for explicit null terminator written after the program
}
#endif

static void boot_beep()
{
#ifdef ENABLE_TONES
  if (g_settings.flags & SETTINGS_FLAG_BOOT_BEEP)
    TV.tone(880, 120);  // one short chirp, like the BBC Micro
#endif
}

void setup()
{
  // Video comes on first, so the banner is on screen within a moment of power-on.
  TV.begin(PAL, 208, 224);
  // TVout's scroll clears one byte past the framebuffer. Park a dummy block there
  // so it can't damage the heap header of an open SD file.
  malloc(2);
  settings_load();
  settings_apply();          // font + H/V position from EEPROM
#ifdef ENABLE_EEPROM
  pinMode(9, INPUT);
  refresh_ecard();           // before the splash, which shows the EEPROM size
#endif

  bool logo = g_settings.flags & SETTINGS_FLAG_LOGO;
  if (!logo) {
    boot_beep();
    print_welcome_setup();   // the keyboard starts up behind the banner
  }

  // PS/2 BAT (power-on self-test) drives CLK during transmission; CLK idles high when done.
  // We wait for 50ms of continuous CLK-high so we never send 0xF4 mid-BAT (bus contention).
  // Hard ceiling of 2s covers slow keyboards and USB-PS/2 adapters (spec max is ~1s).
  delay(2000);
  {
    unsigned long t0 = millis(), last_low = millis();
    while (millis() - t0 < 2000) {
      if (!(PINB & (1 << PB0))) last_low = millis();  // CLK low: keyboard still transmitting
      if (millis() - last_low >= 50) break;            // 50ms of CLK idle: BAT done
    }
  }
  // Now attempt Enable Scanning (0xF4) up to 3 times.
  // Each attempt only runs while CLK is idle, so retries are clean.
  // ps2_host_send() turns interrupts off for about a millisecond, so the picture
  // may jump once here.
  g_keyboard_found = false;
  for (uint8_t attempt = 0; attempt < 3 && !g_keyboard_found; attempt++) {
    if (attempt) delay(100);
    g_keyboard_found = ps2_host_send(0xF4);
  }
  TV.set_hbi_hook(keyboard.begin());

  if (logo) {                // the logo screen waits for a key, so it needs the keyboard
    boot_beep();
    boot_splash();
    print_welcome_setup();
  }

#ifdef ENABLE_EEPROM
  if (g_settings.flags & SETTINGS_FLAG_AUTORUN) {
    // Autorun always loads slot 0
    uint8_t sc = ee_slot_count();
    int ss = ee_slot_size(sc);
    if (ee_read(0) >= '0' && ee_read(0) <= '9') {
      program_end = program_start;
      inStream  = kStreamEEProm;
      eepos     = 0;
      eepos_end = ss;
      inhibitOutput = true;
      runAfterLoad  = true;
    }
  }
#endif
}


/***********************************************************/
// Move every key from the keyboard into the queue, so ESC is never buried
// behind other keys. ESC empties the queue: the keys typed before it are dropped.
static void kq_drain(void)
{
  while (keyboard.available()) {
    int k = kb_read();
    if (k == KEY_ESC) { esc_pending = true; kq_count = 0; }
    else if (k != 0 && kq_count < KQ_SIZE) { kq[(kq_head + kq_count) % KQ_SIZE] = k; kq_count++; }
  }
}
// The next key from the queue, or -1.
static int kq_pop(void)
{
  if (!kq_count) return -1;
  int k = kq[kq_head];
  kq_head = (kq_head + 1) % KQ_SIZE;
  kq_count--;
  return k;
}
static unsigned char breakcheck(void)
{
  kq_drain();
  if (esc_pending) { esc_pending = false; return 1; }
  return 0;
}
// Pause for ms milliseconds. Returns true if ESC was pressed.
static bool wait_ms(uint16_t ms)
{
  unsigned long t0 = millis();
  while (millis() - t0 < ms)
    if (breakcheck()) return true;
  return false;
}
/***********************************************************/
static int inchar()
{
  int v;

  switch(inStream) {
#ifdef ENABLE_FILEIO
  case kStreamFile:
    if(!fp.available()) {   // check first, or the last character is lost
      fp.close();
      goto inchar_loadfinish;
    }
    v = fp.read();
    if(v == NL) v = CR;
    return v;
#endif

#ifdef ENABLE_EEPROM
  case kStreamEEProm:
    if (eepos >= eepos_end) goto inchar_loadfinish;
    v = ee_read(eepos++);
    if (v == '\0' || v == 0xFF) goto inchar_loadfinish;  // 0xFF: never written
    return v;
#endif

  case kStreamMemory:
    v = pgm_read_byte(memPtr++);
    if(v == '\0')
      goto inchar_loadfinish;
    return v;

  case kStreamSerial:
  default:
    while(!kq_count && !esc_pending && !keyboard.available()) {}
    if(esc_pending) { esc_pending = false; return KEY_ESC; }
    if(kq_count) return kq_pop();
    return kb_read();
  }

inchar_loadfinish:
  inStream = kStreamSerial;
  inhibitOutput = false;
  if(runAfterLoad && !load_overflow) {
    runAfterLoad = false;
    triggerRun = true;
  } else {
    uint16_t n = 0;
    unsigned char *p = program_start;
    while (p < program_end) { n++; p += p[sizeof(LINENUM)]; }
    runAfterLoad = false;
    g_load_line_count = (int16_t)n;
  }
  return NL;
}

/***********************************************************/
static void outchar(unsigned char c)
{
  if(inhibitOutput) return;

#ifdef ENABLE_FILEIO
  if(outStream == kStreamFile) {
    fp.write(c);
    return;
  }
#endif
#ifdef ENABLE_EEPROM
  if(outStream == kStreamEEProm) {
    ee_write(eepos, c); eepos++;
    return;
  }
#endif
  if (c == BELL) {   // no glyph for this one
#ifdef ENABLE_TONES
    TV.tone(880, 60);
#endif
    return;
  }
  if (c >= 'a' && c <= 'z') c -= 32;

  // On the last row, do the scrolling here. TVout only scrolls correctly if the
  // screen height is a multiple of the font height; with font4x6 it would first
  // print a row that is partly past the end of the framebuffer.
  bool wraps = c != NL && c != CR && c != '\b' && c != 0 && g_cur_x >= TV.hres() - FONT_W;
  if ((c == NL || wraps) && g_cur_y + 2 * FONT_H > TV.vres()) {
    if (c == NL) {
      TV.set_cursor(0, TV.vres() - FONT_H);  // the position from which TVout scrolls
      TV.print('\n');
      g_cur_x = 0;
    } else {
      TV.shift(FONT_H, UP);
      TV.set_cursor(0, g_cur_y);
      TV.print((char)c);
      g_cur_x = FONT_W;
    }
    TV.set_cursor(g_cur_x, g_cur_y);
    return;
  }
  TV.print((char)c);
  shadow_advance(c);
}

// Print a PROGMEM string to TVout, converting lowercase to uppercase.
// Used for menus and help pages that call TV.print/TV.printPGM directly.
static void tv_print_pgm_upper(const char *p) {
    char c;
    while ((c = pgm_read_byte(p++))) {
        if (c >= 'a' && c <= 'z') c -= 32;
        TV.print(c);
    }
}

/***********************************************************/
/* SD Card helpers */

#ifdef ENABLE_FILEIO

static int initSD( void )
{
  // Always re-initialise, so cards can be swapped at any time
  pinMode(kSD_CS, OUTPUT);

  if( !SD.begin( kSD_CS )) {
    fail(ERR_CARD);
    return kSD_Fail;
  }

  return kSD_OK;
}
#endif

#ifdef ENABLE_FILEIO
void cmd_Files( void )
{
  if( !initSD() ) return;
  File dir = SD.open( "/" );
  dir.seek(0);

  while( true ) {
    File entry = dir.openNextFile();
    if( !entry ) {
      entry.close();
      break;
    }

    if( breakcheck() ) {
      entry.close();
      break;
    }

    // common header
    printmsgNoNL( indentmsg );
    for( const char *n = entry.name(); *n; n++ ) outchar( *n );  // RAM, not PROGMEM
    if( entry.isDirectory() ) {
      printmsgNoNL( slashmsg );
    }

    if( entry.isDirectory() ) {
      // directory ending
      for( int i=strlen( entry.name()) ; i<16 ; i++ ) {
        printmsgNoNL( spacemsg );
      }
      printmsgNoNL( dirextmsg );
    }
    else {
      // file ending
      for( int i=strlen( entry.name()) ; i<17 ; i++ ) {
        printmsgNoNL( spacemsg );
      }
      printUnum( entry.size() );
    }
    line_terminator();
    entry.close();
  }
  dir.close();
}
#endif
