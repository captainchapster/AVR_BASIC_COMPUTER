////////////////////////////////////////////////////////////////////////////////
// 1284 BASIC — Single Chip Computer
// An extension of TinyBASIC Plus, optimised for the 1284 AVR chip
// Authors: Mike Field <hamster@snap.net.nz>, Scott Lawrence <yorgle@gmail.com>,
// Dan, Alex Higgins
// AI assistance from CLAUDE CODE & GEMINI
// See CHANGELOG.md for full version history.
////////////////////////////////////////////////////////////////////////////////

#define kVersion "v1.9"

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

//#define ENABLE_FILEIO         // SD card LOAD/SAVE/FILES support (+11KB flash, -1100 bytes of BASIC memory)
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
#define CARD_LOST (GPIOR0 & 1)   // the card is selected but doesn't answer (see refresh_ecard)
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
//   ENABLE_TONES, 26 string vars; ENABLE_FILEIO on takes kRamFileIO more):
//   TVout framebuffer: 26 bytes/row × 224 rows = 5824 bytes (heap-allocated).
//   26 bytes/row (208px) is the hard limit at 16 MHz — 28+ bytes causes render_line3c to overrun
//   the 1024-cycle Timer1 period, locking out Timer0 ISR and breaking millis()/delay().
//   6799 bytes free without ENABLE_FILEIO, 5699 with it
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
"10 CLS: LOCATE 0,13: PRINT \"JUKEBOX\"\n"
"20 LOCATE 2,1: PRINT \"1 MOUNTAIN KING      GRIEG\"\n"
"30 LOCATE 4,1: PRINT \"2 THE ENTERTAINER    JOPLIN\"\n"
"40 LOCATE 6,1: PRINT \"3 GREENSLEEVES       TRAD\"\n"
"50 LOCATE 8,1: PRINT \"4 FUR ELISE          BEETHOVEN\"\n"
"60 LOCATE 10,1: PRINT \"5 TURKISH MARCH      MOZART\"\n"
"70 LOCATE 12,1: PRINT \"6 CAN-CAN            OFFENBACH\"\n"
"80 LOCATE 14,1: PRINT \"7 MORNING MOOD       GRIEG\"\n"
"90 LOCATE 16,1: PRINT \"8 TOCCATA IN D MINOR BACH\"\n"
"100 LOCATE 18,1: PRINT \"9 THE BLUE DANUBE    STRAUSS\"\n"
"110 LOCATE 21,3: PRINT \"PRESS 1-9      ESC STOPS\"\n"
"120 K=INKEY(): IF K<49 OR K>57 THEN 120\n"
"130 N=K-48: GOSUB 400: READ T,R\n"
"140 FOR P=1 TO R: GOSUB 400: READ A,B: X=0: CLS\n"
"200 LOCATE 0,1: PRINT \"PLAYING \";N;\"  PART \";P;\" OF \";R\n"
"210 READ F,L: IF F=0 THEN 300\n"
"220 IF N=1 AND P>3 THEN F=F*2\n"
"230 Y=200-F/6: W=L*5: IF X+W>207 THEN X=0: CLS\n"
"240 BOX X,Y,W-1,3: LINE X,Y+1,X+W-2,Y+1\n"
"250 TONEW F,L*T-L*T/8: DELAY L*T/8: X=X+W: GOTO 210\n"
"300 IF N=1 THEN T=T*5/6\n"
"310 NEXT P: GOTO 10\n"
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
"600 DATA 494,2,523,3,494,1,440,2,415,3,370,1,415,2,440,6,0,0\n"
"610 DATA 115,2,659,1,622,1,659,1,622,1,659,1,494,1,587,1,523,1,440,3\n"
"620 DATA 262,1,330,1,440,1,494,3,330,1,415,1,494,1,523,3,330,1,659,1\n"
"630 DATA 622,1,659,1,622,1,659,1,494,1,587,1,523,1,440,3,262,1,330,1\n"
"640 DATA 440,1,494,3,330,1,523,1,494,1,440,6,0,0\n"
"650 DATA 105,2,494,1,440,1,415,1,440,1,523,4,587,1,523,1,494,1,523,1\n"
"660 DATA 659,4,698,1,659,1,622,1,659,1,988,1,880,1,831,1,880,1,988,1\n"
"670 DATA 880,1,831,1,880,1,1047,4,880,2,988,2,1047,2,988,2,880,2,831,2\n"
"680 DATA 880,2,659,2,698,2,587,2,523,2,494,2,440,6,0,0\n"
"690 DATA 115,2,523,4,587,1,698,1,659,1,587,1,784,2,784,2,784,1,880,1\n"
"700 DATA 659,1,698,1,587,2,587,2,587,1,698,1,659,1,587,1,523,1,1047,1\n"
"710 DATA 988,1,880,1,784,1,698,1,659,1,587,1,523,4,587,1,698,1,659,1\n"
"720 DATA 587,1,784,2,784,2,784,1,880,1,659,1,698,1,587,2,587,2,587,1\n"
"730 DATA 698,1,659,1,587,1,523,1,784,1,587,1,659,1,523,4,0,0\n"
"740 DATA 170,2,784,3,659,1,587,1,523,1,587,1,659,1,784,3,659,1,587,1\n"
"750 DATA 523,1,587,1,659,1,587,1,659,1,784,2,659,1,784,1,880,1,659,1\n"
"760 DATA 880,1,784,1,659,1,587,1,523,6,0,0\n"
"770 DATA 65,1,880,1,784,1,880,10,784,1,698,1,659,1,587,1,554,4,587,12\n"
"780 DATA 440,1,392,1,440,10,330,2,349,2,277,4,294,12,220,1,196,1,220,10\n"
"790 DATA 196,1,175,1,165,1,147,1,139,4,147,16,0,0\n"
"800 DATA 120,1,294,2,294,2,370,2,440,2,440,6,880,2,880,4,740,2,740,4\n"
"810 DATA 294,2,294,2,370,2,440,2,440,6,880,2,880,4,784,2,784,4,277,2\n"
"820 DATA 277,2,330,2,494,2,494,6,988,2,988,4,784,2,784,4,277,2,277,2\n"
"830 DATA 330,2,494,2,494,6,988,2,988,4,740,2,740,4,294,2,294,2,370,2\n"
"840 DATA 440,2,587,6,1175,2,1175,4,880,2,880,4,294,2,294,2,370,2,440,2\n"
"850 DATA 587,6,1175,2,1175,4,988,2,988,4,659,2,784,2,988,2,880,4,740,2\n"
"860 DATA 659,4,587,10,0,0\n";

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

// Showpieces, games and type-ins added in v1.9
static const char demo_cube_name[] PROGMEM = "WIREFRAME CUBE";
static const char prog_cube[] PROGMEM =
"10 REM WIREFRAME CUBE: TURNS IN 3D USING SIN AND COS\n"
"20 CLS: DIM X(8): DIM Y(8): DIM P(8): DIM Q(8)\n"
"30 LOCATE 27,1: PRINT \"WIREFRAME CUBE   ARROWS: SPIN\";\n"
"40 A=0: B=20: G=6: H=4: N=0\n"
"100 C=COS(A): S=SIN(A): D=COS(B): Z=SIN(B)\n"
"110 FOR I=0 TO 3\n"
"120 U=(I AND 1)*70-35: V=(I/2 AND 1)*70-35\n"
"130 R=(U*C+35*S)/100: W=(U*S-35*C)/100\n"
"140 T=(V*D-W*Z)/100: W=(V*Z+W*D)/100\n"
"150 J=7-I: P(I)=X(I): Q(I)=Y(I): P(J)=X(J): Q(J)=Y(J)\n"
"160 X(I)=104+R*150/(W+200): Y(I)=108+T*208/(W+200)\n"
"170 X(J)=104-R*150/(200-W): Y(J)=108-T*208/(200-W)\n"
"180 NEXT I\n"
"190 IF N=0 THEN 220\n"
"200 LINE P(0),Q(0),P(1),Q(1),0: LINE P(0),Q(0),P(2),Q(2),0: LINE P(0),Q(0),P(4),Q(4),0: LINE P(1),Q(1),P(3),Q(3),0\n"
"205 LINE P(1),Q(1),P(5),Q(5),0: LINE P(2),Q(2),P(3),Q(3),0: LINE P(2),Q(2),P(6),Q(6),0: LINE P(3),Q(3),P(7),Q(7),0\n"
"210 LINE P(4),Q(4),P(5),Q(5),0: LINE P(4),Q(4),P(6),Q(6),0: LINE P(5),Q(5),P(7),Q(7),0: LINE P(6),Q(6),P(7),Q(7),0\n"
"220 LINE X(0),Y(0),X(1),Y(1): LINE X(0),Y(0),X(2),Y(2): LINE X(0),Y(0),X(4),Y(4): LINE X(1),Y(1),X(3),Y(3)\n"
"225 LINE X(1),Y(1),X(5),Y(5): LINE X(2),Y(2),X(3),Y(3): LINE X(2),Y(2),X(6),Y(6): LINE X(3),Y(3),X(7),Y(7)\n"
"230 LINE X(4),Y(4),X(5),Y(5): LINE X(4),Y(4),X(6),Y(6): LINE X(5),Y(5),X(7),Y(7): LINE X(6),Y(6),X(7),Y(7)\n"
"240 N=1: A=(A+G)%360: B=(B+H)%360\n"
"250 K=INKEY(): IF K=29 THEN G=G-2\n"
"260 IF K=28 THEN G=G+2\n"
"270 IF K=11 THEN H=H-2\n"
"280 IF K=10 THEN H=H+2\n"
"290 GOTO 100\n";

static const char demo_mandel_name[] PROGMEM = "MANDELBROT";
static const char prog_mandel[] PROGMEM =
"10 REM MANDELBROT SET, IN WHOLE NUMBERS: 64 STANDS FOR 1\n"
"20 REM EACH 4X4 BLOCK IS ONE POINT: SOLID IF IT IS IN THE SET,\n"
"30 REM A DOT IF IT TAKES MANY STEPS TO ESCAPE\n"
"40 CLS: M=16: T=0: E=0: L=MILLIS()\n"
"50 FOR J=0 TO 55: D=(J-28)*11/4\n"
"60 FOR I=0 TO 51: C=I*4-150: X=0: Y=0: N=0\n"
"70 IF ABS(X)>128 OR ABS(Y)>128 THEN 100\n"
"80 A=X*X/64: B=Y*Y/64: IF A+B>256 THEN 100\n"
"90 Y=X*Y/32+D: X=A-B+C: N=N+1: IF N<M THEN 70\n"
"100 IF N=M THEN BOX I*4,J*4,3,3: BOX I*4+1,J*4+1,1,1: GOTO 130\n"
"110 IF N>=6 THEN BOX I*4+1,J*4+1,1,1: GOTO 130\n"
"120 IF N>=4 THEN PIXEL I*4+1,J*4+1\n"
"130 NEXT I\n"
"140 E=E+MILLIS()-L: L=MILLIS(): T=T+E/1000: E=E%1000\n"
"150 NEXT J\n"
"160 LOCATE 27,0: PRINT \"DRAWN IN \";T;\" SECONDS. PRESS A KEY\";\n"
"170 IF INKEY()=0 THEN 170\n"
"180 CLS\n";

static const char demo_spiro_name[] PROGMEM = "SPIROGRAPH";
static const char prog_spiro[] PROGMEM =
"10 REM SPIROGRAPH: A PEN IN A WHEEL THAT ROLLS ROUND INSIDE A RING\n"
"20 REM THE WHEEL TURNS A/B TIMES AS FAST AS IT GOES ROUND\n"
"30 RSEED MILLIS()\n"
"40 CLS: B=RND(8)+2: A=RND(2*B-1)+1: IF A=B THEN 40\n"
"50 P=RND(40)+30: Q=RND(90-P)+10: S=4\n"
"60 G=A: H=B: WHILE H: R=G%H: G=H: H=R: WEND\n"
"70 E=360*B/G: T=0: N=0: V=0: GOSUB 200\n"
"80 LOCATE 27,0: PRINT \"SPIROGRAPH \";A;\":\";B;\"  KEY: NEXT\";\n"
"90 U=X: W=Y: T=T+S: N=N+S*A: IF N>=360*B THEN N=N-360*B\n"
"100 V=N/B: GOSUB 200: LINE U,W,X,Y\n"
"110 IF INKEY() THEN 40\n"
"120 IF T<E THEN 90\n"
"130 F=MILLIS()\n"
"140 IF INKEY() THEN 40\n"
"150 IF MILLIS()-F<4000 THEN 140\n"
"160 GOTO 40\n"
"200 X=104+(P*COS(T)+Q*COS(V))/100*72/100\n"
"210 Y=108+(P*SIN(T)-Q*SIN(V))/100: RETURN\n";

static const char demo_advent_name[] PROGMEM = "TEXT ADVENTURE";
static const char prog_advent[] PROGMEM =
"10 REM THE DARK LIGHTHOUSE: A TINY TEXT ADVENTURE\n"
"20 REM ROOMS 1-6. EXITS N S E W U D ARE IN THE DATA BELOW.\n"
"30 REM L(I) IS WHERE THING I IS: A ROOM, 99 CARRIED, 0 NOWHERE\n"
"40 DIM N(7): DIM S(7): DIM E(7): DIM W(7): DIM U(7): DIM D(7): DIM L(4)\n"
"50 FOR I=1 TO 6: READ N(I),S(I),E(I),W(I),U(I),D(I): NEXT I\n"
"60 DATA 2,0,4,0,0,0, 0,1,0,0,3,0, 0,0,0,0,0,2\n"
"70 DATA 5,0,0,1,0,0, 0,4,0,0,0,6, 0,0,0,0,5,0\n"
"80 L(1)=2: L(2)=4: L(3)=0: R=1: O=0: T=0\n"
"90 CLS: PRINT \"THE DARK LIGHTHOUSE\": PRINT\n"
"92 PRINT \"A STORM IS COMING, AND THE LAMP\"\n"
"94 PRINT \"IN THE LIGHTHOUSE HAS GONE OUT.\"\n"
"96 PRINT \"LIGHT IT BEFORE A SHIP IS LOST.\"\n"
"98 PRINT \"TYPE HELP FOR THE WORDS TO USE.\"\n"
"100 PRINT: IF R=6 AND L(1)<>99 THEN 180\n"
"110 ON R GOSUB 1010,1020,1030,1040,1050,1060\n"
"120 FOR I=1 TO 3: IF L(I)=R THEN PRINT \"THERE IS \";: GOSUB 1100: PRINT \" HERE.\"\n"
"130 NEXT I\n"
"140 PRINT \"EXITS:\";: IF N(R) THEN PRINT \" NORTH\";\n"
"150 IF S(R) THEN PRINT \" SOUTH\";\n"
"152 IF E(R) THEN PRINT \" EAST\";\n"
"154 IF W(R) THEN PRINT \" WEST\";\n"
"156 IF U(R) THEN PRINT \" UP\";\n"
"158 IF D(R) THEN PRINT \" DOWN\";\n"
"160 PRINT: GOTO 200\n"
"180 PRINT \"IT IS PITCH DARK. YOU HEAR WATER\": PRINT \"DRIPPING. STEPS LEAD UP.\"\n"
"200 INPUT \"WHAT NOW\"; A$: T=T+1\n"
"210 WHILE LEFT$(A$,1)=\" \": A$=MID$(A$,2): WEND\n"
"220 K=0: FOR I=1 TO LEN(A$): IF K=0 AND MID$(A$,I,1)=\" \" THEN K=I\n"
"230 NEXT I: IF K=0 THEN V$=A$: N$=\"\": GOTO 250\n"
"240 V$=LEFT$(A$,K-1): N$=MID$(A$,K+1)\n"
"250 WHILE LEFT$(N$,1)=\" \": N$=MID$(N$,2): WEND\n"
"255 IF LEFT$(N$,4)=\"THE \" THEN N$=MID$(N$,5): GOTO 250\n"
"260 V$=LEFT$(V$,3): N$=LEFT$(N$,3): IF V$=\"GO\" THEN V$=N$\n"
"270 G=0: IF V$=\"N\" OR V$=\"NOR\" THEN G=1\n"
"272 IF V$=\"S\" OR V$=\"SOU\" THEN G=2\n"
"274 IF V$=\"E\" OR V$=\"EAS\" THEN G=3\n"
"276 IF V$=\"W\" OR V$=\"WES\" THEN G=4\n"
"278 IF V$=\"U\" OR V$=\"UP\" THEN G=5\n"
"280 IF V$=\"D\" OR V$=\"DOW\" THEN G=6\n"
"290 IF G THEN 400\n"
"300 IF V$=\"L\" OR V$=\"LOO\" THEN 100\n"
"310 IF V$=\"I\" OR V$=\"INV\" THEN 500\n"
"320 IF V$=\"GET\" OR V$=\"TAK\" THEN 600\n"
"330 IF V$=\"DRO\" THEN 650\n"
"340 IF V$=\"OPE\" OR V$=\"UNL\" THEN 700\n"
"350 IF V$=\"LIG\" OR V$=\"FIL\" OR V$=\"POU\" OR V$=\"USE\" THEN 750\n"
"360 IF V$=\"HEL\" THEN 800\n"
"370 IF V$=\"QUI\" THEN END\n"
"380 PRINT \"I DON'T KNOW HOW TO DO THAT.\": GOTO 200\n"
"400 ON G GOSUB 410,412,414,416,418,420: IF X THEN R=X: GOTO 100\n"
"405 PRINT \"YOU CAN'T GO THAT WAY.\": GOTO 200\n"
"410 X=N(R): RETURN\n"
"412 X=S(R): RETURN\n"
"414 X=E(R): RETURN\n"
"416 X=W(R): RETURN\n"
"418 X=U(R): RETURN\n"
"420 X=D(R): RETURN\n"
"500 PRINT \"YOU ARE CARRYING:\": X=0\n"
"510 FOR I=1 TO 3: IF L(I)=99 THEN PRINT \"  \";: GOSUB 1100: PRINT: X=1\n"
"520 NEXT I: IF X=0 THEN PRINT \"  NOTHING.\"\n"
"530 GOTO 200\n"
"600 GOSUB 900: IF K=0 THEN PRINT \"GET WHAT?\": GOTO 200\n"
"610 IF R=6 AND L(1)<>99 THEN PRINT \"IT IS TOO DARK TO SEE.\": GOTO 200\n"
"620 IF L(K)<>R THEN PRINT \"IT ISN'T HERE.\": GOTO 200\n"
"630 L(K)=99: PRINT \"TAKEN.\": GOTO 200\n"
"650 GOSUB 900: IF K=0 THEN PRINT \"DROP WHAT?\": GOTO 200\n"
"660 IF L(K)<>99 THEN PRINT \"YOU DON'T HAVE IT.\": GOTO 200\n"
"670 L(K)=R: PRINT \"DROPPED.\": GOTO 200\n"
"700 IF R<>6 THEN PRINT \"THERE IS NOTHING TO OPEN.\": GOTO 200\n"
"710 IF L(1)<>99 THEN PRINT \"IT IS TOO DARK TO SEE.\": GOTO 200\n"
"720 IF O THEN PRINT \"IT IS OPEN ALREADY.\": GOTO 200\n"
"730 IF L(2)<>99 THEN PRINT \"THE CHEST IS LOCKED.\": GOTO 200\n"
"740 O=1: L(3)=6: PRINT \"THE RUSTY KEY TURNS. INSIDE IS\": PRINT \"A CAN OF LAMP OIL.\": GOTO 200\n"
"750 IF R<>3 THEN PRINT \"THERE IS NOTHING TO LIGHT HERE.\": GOTO 200\n"
"760 IF L(3)<>99 THEN PRINT \"THE TANK IS DRY. IT NEEDS OIL.\": GOTO 200\n"
"770 PRINT: PRINT \"YOU FILL THE TANK AND LIGHT THE\": PRINT \"LAMP. ITS BEAM SWEEPS THE WAVES.\"\n"
"780 PRINT \"OUT AT SEA, THE SHIP TURNS AWAY\": PRINT \"FROM THE ROCKS, JUST IN TIME.\": PRINT\n"
"790 PRINT \"YOU WON IN \";T;\" MOVES.\": END\n"
"800 PRINT \"GO NORTH (OR N), S, E, W, UP, DOWN\"\n"
"810 PRINT \"LOOK, INV, GET, DROP, OPEN, LIGHT,\": PRINT \"QUIT. TWO WORDS AT MOST.\": GOTO 200\n"
"900 K=0: IF N$=\"LAN\" OR N$=\"LAM\" THEN K=1\n"
"910 IF N$=\"KEY\" THEN K=2\n"
"920 IF N$=\"OIL\" OR N$=\"CAN\" THEN K=3\n"
"930 RETURN\n"
"1010 PRINT \"YOU STAND ON A COLD STONY SHORE.\": PRINT \"WAVES CRASH. A LIGHTHOUSE RISES\"\n"
"1015 PRINT \"TO THE NORTH. A PATH RUNS EAST.\": RETURN\n"
"1020 PRINT \"INSIDE THE LIGHTHOUSE. IRON\": PRINT \"STAIRS SPIRAL UP INTO THE DARK.\": RETURN\n"
"1030 PRINT \"THE LAMP ROOM. THE GREAT LAMP IS\": PRINT \"COLD, ITS OIL TANK DRY. FAR OUT,\"\n"
"1035 PRINT \"A SHIP DRIFTS TOWARDS THE ROCKS.\": RETURN\n"
"1040 PRINT \"A FISHERMAN'S HUT. NETS HANG\": PRINT \"FROM THE BEAMS.\": RETURN\n"
"1050 PRINT \"A WINDY CLIFF TOP. STEPS CUT IN\": PRINT \"THE ROCK GO DOWN TO A SEA CAVE.\": RETURN\n"
"1060 PRINT \"A DRIPPING SEA CAVE. AN OLD CHEST\": PRINT \"SITS ON THE SAND, \";\n"
"1065 IF O THEN PRINT \"OPEN.\" ELSE PRINT \"SHUT.\"\n"
"1070 RETURN\n"
"1100 IF I=1 THEN PRINT \"A LANTERN\";\n"
"1110 IF I=2 THEN PRINT \"A RUSTY KEY\";\n"
"1120 IF I=3 THEN PRINT \"A CAN OF OIL\";\n"
"1130 RETURN\n";

#ifdef ENABLE_TONES
static const char demo_clock_name[] PROGMEM = "CLOCK";
static const char prog_clock[] PROGMEM =
"10 REM CLOCK: SET THE TIME, THEN IT TICKS. THE BOARD HAS NO\n"
"20 REM CLOCK CHIP, SO IT COUNTS MILLIS() FROM WHEN YOU START IT\n"
"30 CLS: PRINT \"ANALOGUE CLOCK\": PRINT\n"
"40 INPUT \"HOUR (0-23)\"; H: INPUT \"MINUTE (0-59)\"; M: S=0\n"
"50 IF H<0 OR H>23 OR M<0 OR M>59 THEN 40\n"
"60 CLS: R=100\n"
"70 REM THE FACE: 72 PIXELS ACROSS FOR EVERY 100 DOWN LOOKS ROUND\n"
"80 FOR I=0 TO 360 STEP 6: X=104+SIN(I)*72/100: Y=108-COS(I)\n"
"90 IF I THEN LINE U,W,X,Y\n"
"100 U=X: W=Y: NEXT I\n"
"110 FOR I=0 TO 330 STEP 30: L=88: IF I%90=0 THEN L=80\n"
"120 LINE 104+SIN(I)*L/100*72/100,108-COS(I)*L/100,104+SIN(I)*94/100*72/100,108-COS(I)*94/100\n"
"130 NEXT I\n"
"140 T=MILLIS(): A=0: B=0: C=0: D=0: E=0: F=0: N=0\n"
"150 REM ERASE THE OLD HANDS, THEN DRAW THE NEW ONES\n"
"160 IF N THEN LINE 104,108,A,B,0: LINE 104,108,C,D,0: LINE 104,108,E,F,0\n"
"170 I=S*6: A=104+SIN(I)*78/100*72/100: B=108-COS(I)*78/100\n"
"180 I=M*6+S/10: C=104+SIN(I)*70/100*72/100: D=108-COS(I)*70/100\n"
"190 I=H%12*30+M/2: E=104+SIN(I)*45/100*72/100: F=108-COS(I)*45/100\n"
"200 LINE 104,108,E,F: LINE 104,108,C,D: LINE 104,108,A,B: N=1\n"
"210 LOCATE 27,13: IF H<10 THEN PRINT \"0\";\n"
"220 PRINT H;\":\";: IF M<10 THEN PRINT \"0\";\n"
"230 PRINT M;\":\";: IF S<10 THEN PRINT \"0\";\n"
"240 PRINT S;\n"
"250 TONE 1800,4\n"
"260 IF MILLIS()-T<1000 THEN 260\n"
"270 T=T+1000: S=S+1: IF S<60 THEN 160\n"
"280 S=0: M=M+1: IF M<60 THEN 160\n"
"290 M=0: H=(H+1)%24: GOTO 160\n";

static const char demo_hangman_name[] PROGMEM = "HANGMAN";
static const char prog_hangman[] PROGMEM =
"10 REM HANGMAN: GUESS THE WORD ONE LETTER AT A TIME\n"
"20 REM F(K) IS 1 ONCE LETTER K (0=A) HAS BEEN TRIED\n"
"30 DIM F(26): RSEED MILLIS()\n"
"40 RESTORE: READ C: FOR I=0 TO RND(C): READ W$: NEXT I\n"
"50 CLS: FOR I=0 TO 25: F(I)=0: NEXT I: B=0: G$=\"\"\n"
"60 LOCATE 1,1: PRINT \"HANGMAN\": LOCATE 3,1: PRINT \"TYPE A LETTER\"\n"
"70 LINE 110,150,200,150: LINE 130,150,130,20: LINE 130,20,175,20\n"
"80 LINE 175,20,175,32: LINE 130,40,150,20\n"
"100 LOCATE 21,1: R=0: FOR I=1 TO LEN(W$): K=ASC(MID$(W$,I,1))-65\n"
"110 IF F(K) THEN PRINT CHR$(K+65);\" \"; ELSE PRINT \"_ \";: R=R+1\n"
"120 NEXT I\n"
"130 LOCATE 23,1: PRINT \"MISSES: \";G$\n"
"140 IF R=0 THEN 400\n"
"150 IF B=6 THEN 450\n"
"200 K=INKEY(): IF K<97 OR K>122 THEN 200\n"
"210 K=K-97: IF F(K) THEN TONE 150,80: GOTO 200\n"
"220 F(K)=1: H=0: FOR I=1 TO LEN(W$): IF ASC(MID$(W$,I,1))-65=K THEN H=1\n"
"230 NEXT I\n"
"240 IF H THEN TONE 880,60: GOTO 100\n"
"250 B=B+1: G$=G$+CHR$(K+65): TONE 110,200\n"
"260 ON B GOSUB 300,310,320,330,340,350: GOTO 100\n"
"300 CIRCLE 175,42,10: RETURN\n"
"310 LINE 175,52,175,95: RETURN\n"
"320 LINE 175,62,160,80: RETURN\n"
"330 LINE 175,62,190,80: RETURN\n"
"340 LINE 175,95,163,122: RETURN\n"
"350 LINE 175,95,187,122: RETURN\n"
"400 LOCATE 25,1: PRINT \"WELL DONE!\"\n"
"410 FOR I=0 TO 3: TONEW 523+I*131,120: NEXT I: GOTO 500\n"
"450 LOCATE 21,1: FOR I=1 TO LEN(W$): PRINT MID$(W$,I,1);\" \";: NEXT I\n"
"460 LOCATE 25,1: PRINT \"UNLUCKY! THE WORD WAS \";W$\n"
"470 TONEW 196,300: TONEW 147,500\n"
"500 LOCATE 26,1: PRINT \"PLAY AGAIN? Y/N\"\n"
"510 K=INKEY(): IF K=121 THEN 40\n"
"520 IF K<>110 THEN 510\n"
"530 CLS\n"
"1000 DATA 50\n"
"1010 DATA \"COMPUTER\",\"KEYBOARD\",\"MONITOR\",\"CASSETTE\",\"JOYSTICK\"\n"
"1020 DATA \"PIXEL\",\"SPRITE\",\"PRINTER\",\"MEMORY\",\"BINARY\",\"CURSOR\"\n"
"1030 DATA \"PROGRAM\",\"VARIABLE\",\"SUBROUTINE\",\"LIGHTHOUSE\",\"PIRATE\"\n"
"1040 DATA \"TREASURE\",\"DRAGON\",\"CASTLE\",\"WIZARD\",\"ROCKET\",\"PLANET\"\n"
"1050 DATA \"ASTEROID\",\"GALAXY\",\"SATELLITE\",\"VOLCANO\",\"GLACIER\"\n"
"1060 DATA \"PENGUIN\",\"GIRAFFE\",\"OCTOPUS\",\"KANGAROO\",\"CROCODILE\"\n"
"1070 DATA \"ORCHESTRA\",\"TRUMPET\",\"VIOLIN\",\"GUITAR\",\"MELODY\"\n"
"1080 DATA \"PUZZLE\",\"MYSTERY\",\"LANTERN\",\"COMPASS\",\"JOURNEY\"\n"
"1090 DATA \"SANDWICH\",\"PANCAKE\",\"CRUMPET\",\"AVOCADO\",\"BISCUIT\",\"MARMALADE\"\n";

static const char demo_hilo_name[] PROGMEM = "HI-LO";
static const char prog_hilo[] PROGMEM =
"10 REM HI-LO: GUESS MY NUMBER. THE BAR SHOWS WHERE IT CAN STILL BE\n"
"20 RSEED MILLIS()\n"
"30 CLS: PRINT \"HI-LO\": PRINT: PRINT \"I'M THINKING OF A NUMBER\"\n"
"40 PRINT \"FROM 1 TO 100. CAN YOU GUESS IT?\"\n"
"50 N=RND(100)+1: T=0: L=1: H=100: GOSUB 300\n"
"60 LOCATE 7,0: PRINT \"                                \": LOCATE 7,0\n"
"70 INPUT \"YOUR GUESS\"; G\n"
"80 LOCATE 9,0: IF G<1 OR G>100 THEN PRINT \"FROM 1 TO 100, PLEASE.        \": GOTO 60\n"
"90 T=T+1: IF G<N THEN PRINT G;\" IS TOO LOW.             \": TONE 330,150: IF G>=L THEN L=G+1\n"
"100 IF G>N THEN PRINT G;\" IS TOO HIGH.            \": TONE 660,150: IF G<=H THEN H=G-1\n"
"110 IF G=N THEN 200\n"
"120 GOSUB 300: GOTO 60\n"
"200 PRINT \"YES! IT WAS \";N;\".                 \": L=N: H=N: GOSUB 300\n"
"210 LOCATE 11,0: PRINT \"YOU GOT IT IN \";T;\" GUESSES.\"\n"
"220 IF T<=7 THEN PRINT \"EXCELLENT!\" ELSE PRINT \"TRY TO HALVE THE GAP EACH TIME.\"\n"
"230 FOR I=0 TO 4: TONEW 392+I*98,90: NEXT I\n"
"240 LOCATE 26,0: PRINT \"PLAY AGAIN? Y/N\"\n"
"250 K=INKEY(): IF K=121 THEN 30\n"
"260 IF K<>110 THEN 250\n"
"270 CLS: END\n"
"300 REM THE BAR: 2 PIXELS FOR EACH NUMBER, LIT FROM L TO H\n"
"310 FOR Y=150 TO 157: LINE 4,Y,203,Y,0: LINE 3+L*2,Y,4+H*2,Y: NEXT Y\n"
"320 LOCATE 21,0: PRINT \"  1\";: LOCATE 21,30: PRINT \"100\"\n"
"330 LOCATE 17,0: PRINT \"IT IS FROM \";L;\" TO \";H;\"        \": RETURN\n";

static const char demo_wordrain_name[] PROGMEM = "WORD RAIN";
static const char prog_wordrain[] PROGMEM =
"10 REM WORD RAIN: TYPE EACH WORD BEFORE IT HITS THE GROUND\n"
"20 REM IT FALLS FASTER WITH EVERY WORD YOU GET\n"
"30 RSEED MILLIS(): RESTORE: READ N: B$=\"                \"\n"
"40 CLS: S=0: V=3: D=700: LINE 0,219,207,219: GOSUB 450: GOSUB 500\n"
"100 K=INKEY(): IF K=0 THEN 150\n"
"110 IF K<>ASC(MID$(W$,P+1,1))+32 THEN TONE 110,40: GOTO 150\n"
"120 P=P+1: TONE 1400,8: GOSUB 400: IF P=LEN(W$) THEN 300\n"
"150 IF MILLIS()-T<D THEN 100\n"
"160 T=T+D: LOCATE R,Q: PRINT LEFT$(B$,LEN(W$));: R=R+1\n"
"170 IF R=27 THEN 350\n"
"180 GOSUB 400: GOTO 100\n"
"300 S=S+LEN(W$): LOCATE R,Q: PRINT LEFT$(B$,LEN(W$));\n"
"310 TONEW 880,40: TONEW 1320,60: D=D-25: IF D<180 THEN D=180\n"
"320 GOSUB 450: GOSUB 500: GOTO 100\n"
"350 V=V-1: TONEW 150,300: GOSUB 450: IF V=0 THEN 600\n"
"360 GOSUB 500: GOTO 100\n"
"400 LOCATE R,Q: PRINT LEFT$(B$,P);MID$(W$,P+1);: RETURN\n"
"450 LOCATE 0,0: PRINT \"WORD RAIN  SCORE \";S;\"  LIVES \";V;\" \";: RETURN\n"
"500 K=RND(N): RESTORE: READ X: FOR I=0 TO K: READ W$: NEXT I\n"
"510 P=0: R=2: Q=RND(35-LEN(W$)): T=MILLIS(): GOSUB 400: RETURN\n"
"600 LOCATE 12,12: PRINT \"GAME OVER\"\n"
"610 LOCATE 14,8: PRINT \"YOU SCORED \";S\n"
"620 LOCATE 16,8: PRINT \"PLAY AGAIN? Y/N\"\n"
"630 K=INKEY(): IF K=121 THEN 40\n"
"640 IF K<>110 THEN 630\n"
"650 CLS\n"
"1000 DATA 60\n"
"1010 DATA \"CAT\",\"DOG\",\"SUN\",\"MAP\",\"KEY\",\"BIT\",\"BYTE\",\"CODE\",\"DISK\",\"GAME\"\n"
"1020 DATA \"TAPE\",\"LOOP\",\"JUMP\",\"STAR\",\"MOON\",\"SHIP\",\"WAVE\",\"ROCK\",\"TREE\",\"BIRD\"\n"
"1030 DATA \"PIXEL\",\"SOUND\",\"CHIP\",\"SCREEN\",\"BASIC\",\"PRINT\",\"RANDOM\",\"LETTER\"\n"
"1040 DATA \"PLANET\",\"ROCKET\",\"CASTLE\",\"DRAGON\",\"GARDEN\",\"WINDOW\",\"SILVER\"\n"
"1050 DATA \"KEYBOARD\",\"COMPUTER\",\"JOYSTICK\",\"MONITOR\",\"CASSETTE\",\"MEMORY\"\n"
"1060 DATA \"QUICK\",\"BROWN\",\"FOX\",\"JUMPS\",\"OVER\",\"LAZY\",\"ZEBRA\",\"QUARTZ\",\"JAZZ\"\n"
"1070 DATA \"VELVET\",\"YOGURT\",\"KETTLE\",\"PUZZLE\",\"ORANGE\",\"PURPLE\",\"YELLOW\"\n"
"1080 DATA \"THUNDER\",\"LIGHTNING\",\"WHISPER\"\n";

static const char demo_bricks_name[] PROGMEM = "BRICK BASH";
static const char prog_bricks[] PROGMEM =
"10 REM BRICK BASH: ARROWS (OR A AND D) MOVE THE BAT\n"
"20 REM K(I) IS 1 WHILE BRICK I IS STANDING: 8 ACROSS, 5 DOWN\n"
"30 DIM K(40): RSEED MILLIS(): S=0: L=3: F=20\n"
"40 CLS: N=40: Z=1: FOR I=0 TO 39: K(I)=1: GOSUB 500: NEXT I\n"
"50 B=90: BOX B,212,27,3: GOSUB 600\n"
"60 X=B+13: Y=120: H=RND(3)-1: V=2: DELAY 800\n"
"100 T=MILLIS(): BOX X,Y,1,1,0: X=X+H: Y=Y+V\n"
"110 IF X<0 THEN X=0: H=ABS(H)\n"
"120 IF X>205 THEN X=205: H=-ABS(H)\n"
"130 IF Y<10 THEN Y=10: V=2\n"
"140 IF Y>=19 AND Y<60 THEN GOSUB 700: IF N=0 THEN 900\n"
"150 IF V>0 AND Y>=209 AND Y<=212 THEN IF X+1>=B AND X<=B+27 THEN V=-2: H=(X-B-13)/5: TONE 600,15\n"
"160 IF Y>221 THEN 800\n"
"170 BOX X,Y,1,1\n"
"180 K=INKEY(): IF K=29 OR K=97 THEN D=-12: GOSUB 650\n"
"190 IF K=28 OR K=100 THEN D=12: GOSUB 650\n"
"200 IF MILLIS()-T<F THEN 200\n"
"210 GOTO 100\n"
"500 C=I%8*26+2: E=I/8*8+20: FOR J=0 TO 5: LINE C,E+J,C+23,E+J,Z: NEXT J: RETURN\n"
"600 LOCATE 0,0: PRINT \"BRICK BASH  SCORE \";S;\"  BALLS \";L;\" \";: RETURN\n"
"650 BOX B,212,27,3,0: B=B+D: IF B<0 THEN B=0\n"
"660 IF B>180 THEN B=180\n"
"670 BOX B,212,27,3: RETURN\n"
"700 C=(X+1)/26: R=(Y-19)/8: IF R>4 OR C>7 THEN RETURN\n"
"710 I=R*8+C: IF K(I)=0 THEN RETURN\n"
"720 K(I)=0: Z=0: GOSUB 500: V=-V: S=S+(5-R)*10: N=N-1: TONE 1300-R*150,20\n"
"730 GOSUB 600: RETURN\n"
"800 L=L-1: GOSUB 600: TONEW 200,150: TONEW 120,300: IF L=0 THEN 950\n"
"810 GOTO 60\n"
"900 BOX X,Y,1,1,0: FOR I=0 TO 4: TONEW 523+I*131,80: NEXT I\n"
"910 IF F>8 THEN F=F-4\n"
"920 BOX B,212,27,3,0: GOTO 40\n"
"950 LOCATE 14,12: PRINT \"GAME OVER\": LOCATE 16,9: PRINT \"PLAY AGAIN? Y/N\"\n"
"960 K=INKEY(): IF K=121 THEN S=0: L=3: F=20: GOTO 40\n"
"970 IF K<>110 THEN 960\n"
"980 CLS\n";

static const char demo_worm_name[] PROGMEM = "WORM";
static const char prog_worm[] PROGMEM =
"10 REM WORM: STEER WITH THE ARROWS OR WASD. EAT, GROW, DON'T CRASH\n"
"20 REM THE BODY IS A RING OF CELLS IN X() AND Y(), TAIL T TO HEAD H\n"
"30 DIM X(300): DIM Y(300): RSEED MILLIS()\n"
"40 SDEF 1,$7E,$FF,$FF,$FF,$FF,$FF,$FF,$7E\n"
"50 SDEF 2,$18,$3C,$7E,$FF,$FF,$7E,$3C,$18\n"
"60 CLS: S=0: H=4: T=0: G=0: D=1: N=1: P=180: LINE 0,15,207,15\n"
"70 FOR I=0 TO 4: X(I)=8+I: Y(I)=12: SPRITE 1,X(I)*8,16+Y(I)*8: NEXT I\n"
"80 GOSUB 500: GOSUB 600\n"
"100 W=MILLIS(): IF (N+2)%4<>D THEN D=N\n"
"110 U=X(H): V=Y(H): IF D=0 THEN V=V-1\n"
"120 IF D=1 THEN U=U+1\n"
"130 IF D=2 THEN V=V+1\n"
"140 IF D=3 THEN U=U-1\n"
"150 IF U<0 OR U>25 OR V<0 OR V>25 THEN 800\n"
"160 E=0: IF U=A AND V=B THEN E=1: G=G+3: S=S+10: TONE 880,30\n"
"170 IF E=0 THEN IF POINT(U*8+4,V*8+20) THEN 800\n"
"180 H=(H+1)%300: X(H)=U: Y(H)=V: SPRITE 1,U*8,16+V*8\n"
"190 IF G>0 THEN G=G-1 ELSE SPRITE 1,X(T)*8,16+Y(T)*8,0: T=(T+1)%300\n"
"200 IF E THEN GOSUB 500: GOSUB 600: IF P>70 THEN P=P-6\n"
"210 K=INKEY(): IF K=11 OR K=119 THEN N=0\n"
"220 IF K=28 OR K=100 THEN N=1\n"
"230 IF K=10 OR K=115 THEN N=2\n"
"240 IF K=29 OR K=97 THEN N=3\n"
"250 IF MILLIS()-W<P THEN 210\n"
"260 GOTO 100\n"
"500 A=RND(26): B=RND(26): IF POINT(A*8+4,B*8+20) THEN 500\n"
"510 SPRITE 2,A*8,16+B*8: RETURN\n"
"600 LOCATE 0,0: PRINT \"WORM   SCORE \";S;\"   LENGTH \";(H-T+300)%300+1;\" \";: RETURN\n"
"800 TONEW 300,100: TONEW 150,400\n"
"810 LOCATE 12,13: PRINT \"CRASH!\": LOCATE 14,9: PRINT \"PLAY AGAIN? Y/N\"\n"
"820 K=INKEY(): IF K=121 THEN 60\n"
"830 IF K<>110 THEN 820\n"
"840 CLS\n";

static const char demo_artillery_name[] PROGMEM = "ARTILLERY";
static const char prog_artillery[] PROGMEM =
"10 REM ARTILLERY DUEL: TWO CANNONS, A HILL, AND A CHANGING WIND\n"
"20 REM SHELL POSITIONS ARE IN 16THS OF A PIXEL SO THEY FLY SMOOTHLY\n"
"30 DIM G(208): RSEED MILLIS(): SDEF 1,0,0,$18,$3C,$7E,$FF,$FF,$7E\n"
"40 Q=1: E=0: F=0\n"
"100 CLS: H=600: S=0\n"
"110 FOR X=0 TO 207: S=S+RND(5)-2: IF S>6 THEN S=6\n"
"120 IF S<-6 THEN S=-6\n"
"130 H=H+S: IF H<420 THEN H=420: S=2\n"
"140 IF H>800 THEN H=800: S=-2\n"
"150 G(X)=H/4: NEXT X\n"
"160 FOR X=10 TO 30: G(X)=G(20): NEXT X: FOR X=176 TO 196: G(X)=G(186): NEXT X\n"
"170 FOR X=0 TO 207: LINE X,G(X),X,223: NEXT X\n"
"180 J=20: K=G(20)-8: L=186: M=G(186)-8: SPRITE 1,J-4,K: SPRITE 1,L-4,M\n"
"190 W=RND(7)-3\n"
"200 LOCATE 0,0: PRINT \"PLAYER \";Q;\"  WINS \";E;\"-\";F;\"  WIND \";\n"
"210 IF W<0 THEN PRINT LEFT$(\"<<<\",-W);\"   \";\n"
"220 IF W>0 THEN PRINT LEFT$(\">>>\",W);\"   \";\n"
"230 IF W=0 THEN PRINT \"NONE\";\n"
"240 LOCATE 1,0: PRINT \"                                 \": LOCATE 1,0\n"
"250 INPUT \"ANGLE (0-90)\"; A: IF A<0 OR A>90 THEN 240\n"
"260 LOCATE 2,0: PRINT \"                                 \": LOCATE 2,0\n"
"270 INPUT \"POWER (1-100)\"; P: IF P<1 OR P>100 THEN 260\n"
"280 U=P*COS(A)/100*14/10: V=-(P*SIN(A)/100*14/10): R=-1\n"
"290 IF Q=1 THEN X=J*16: Y=(K-1)*16 ELSE X=L*16: Y=(M-1)*16: U=-U\n"
"300 GOSUB 420: X=X+U: Y=Y+V: V=V+4: U=U+W: C=X/16: D=Y/16\n"
"310 IF C<0 OR C>207 OR D>223 THEN 500\n"
"320 IF D<24 THEN 300\n"
"330 IF POINT(C,D) THEN 450\n"
"340 PIXEL C,D,2: R=C: Z=D: DELAY 12: GOTO 300\n"
"420 IF R>=0 THEN PIXEL R,Z,2: R=-1\n"
"430 RETURN\n"
"450 FOR I=1 TO 8: CIRCLE C,D,I: TONE 60+RND(120),25: DELAY 20: NEXT I\n"
"460 FOR I=-9 TO 9: B=SQR(81-I*I): LINE C-B,D+I,C+B,D+I,0: NEXT I\n"
"470 IF ABS(C-J)<10 AND ABS(D-K-4)<10 THEN F=F+1: N=2: GOTO 600\n"
"480 IF ABS(C-L)<10 AND ABS(D-M-4)<10 THEN E=E+1: N=1: GOTO 600\n"
"490 SPRITE 1,J-4,K: SPRITE 1,L-4,M\n"
"500 Q=3-Q: W=W+RND(3)-1: IF W>3 THEN W=3\n"
"510 IF W<-3 THEN W=-3\n"
"520 GOTO 200\n"
"600 FOR I=1 TO 12: CIRCLE C,D,I: TONE 40+RND(80),30: DELAY 30: NEXT I\n"
"610 LOCATE 5,9: PRINT \"PLAYER \";N;\" WINS!\"\n"
"620 LOCATE 7,9: PRINT \"PRESS A KEY\"\n"
"630 IF INKEY()=0 THEN 630\n"
"640 GOTO 100\n";

static const char demo_morse_name[] PROGMEM = "MORSE CODE";
static const char prog_morse[] PROGMEM =
"10 REM MORSE CODE: SEND A MESSAGE, OR TEST YOUR EAR\n"
"20 REM EACH CODE IS A NUMBER. ITS DIGITS FROM THE RIGHT: 1 DOT, 2 DASH\n"
"30 DIM M(36): FOR I=0 TO 35: READ M(I): NEXT I: U=80\n"
"40 DATA 21,1112,1212,112,1,1211,122,1111,11,2221,212,1121,22\n"
"50 DATA 12,222,1221,2122,121,111,2,211,2111,221,2112,2212,1122\n"
"60 DATA 22222,22221,22211,22111,21111,11111,11112,11122,11222,12222\n"
"100 CLS: PRINT \"MORSE CODE\": PRINT\n"
"110 PRINT \"1  SEND A MESSAGE\": PRINT \"2  GUESS THE LETTERS\": PRINT\n"
"120 PRINT \"A DOT IS \";U;\" MS. ESC STOPS.\"\n"
"130 K=INKEY(): IF K=49 THEN 200\n"
"140 IF K=50 THEN 400\n"
"150 GOTO 130\n"
"200 CLS: F=1: PRINT \"TYPE A MESSAGE:\": INPUT A$: PRINT\n"
"210 FOR I=1 TO LEN(A$): C=ASC(MID$(A$,I,1))\n"
"220 IF C=32 THEN PRINT \"  \";: DELAY U*4: GOTO 260\n"
"230 K=-1: IF C>=65 AND C<=90 THEN K=C-65\n"
"240 IF C>=48 AND C<=57 THEN K=C-48+26\n"
"250 IF K>=0 THEN PRINT CHR$(C);: GOSUB 600: PRINT \" \";\n"
"260 NEXT I\n"
"270 PRINT: PRINT: PRINT \"PRESS A KEY\"\n"
"280 IF INKEY()=0 THEN 280\n"
"290 GOTO 100\n"
"400 S=0: F=0: FOR R=1 TO 10: CLS: PRINT \"GUESS THE LETTERS: \";R;\" OF 10\"\n"
"410 PRINT \"SCORE \";S: PRINT: PRINT \"LISTEN... (SPACE PLAYS IT AGAIN)\"\n"
"420 K=RND(26): Q=K: PRINT: GOSUB 600\n"
"430 C=INKEY(): IF C=32 THEN K=Q: GOSUB 600: GOTO 430\n"
"440 IF C<97 OR C>122 THEN 430\n"
"450 IF C-97=Q THEN S=S+1: PRINT \"YES, \";CHR$(Q+65);\"  \";: TONEW 1200,80: GOTO 470\n"
"460 PRINT \"NO, IT WAS \";CHR$(Q+65);\"  \";: TONEW 150,300: DELAY 300\n"
"470 F=1: K=Q: GOSUB 600: F=0: DELAY 900: NEXT R\n"
"480 CLS: PRINT \"YOU GOT \";S;\" OUT OF 10\": PRINT: GOTO 270\n"
"600 REM PLAY CODE K, SHOWING EACH DOT AND DASH AS IT SOUNDS\n"
"610 V=M(K)\n"
"620 D=V%10: V=V/10: IF F THEN IF D=1 THEN PRINT \".\";\n"
"625 IF F THEN IF D=2 THEN PRINT \"-\";\n"
"627 IF D=1 THEN TONEW 700,U\n"
"630 IF D=2 THEN TONEW 700,U*3\n"
"640 DELAY U: IF V THEN 620\n"
"650 DELAY U*2: RETURN\n";
#endif

#ifdef ENABLE_TONES
#define NUM_DEMOS 25
#else
#define NUM_DEMOS 11
#endif

static const char * const demo_names[NUM_DEMOS] PROGMEM = {
  demo0_name, demo1_name, demo2_name, demo3_name, demo4_name, demo5_name, demo6_name,
  demo_cube_name, demo_mandel_name, demo_spiro_name, demo_advent_name
#ifdef ENABLE_TONES
  , demo7_name, demo8_name, demo9_name, demo10_name, demo11_name, demo12_name,
  demo_clock_name, demo_hangman_name, demo_hilo_name, demo_wordrain_name, demo_bricks_name, demo_worm_name, demo_artillery_name, demo_morse_name
#endif
};
static const char * const demo_progs[NUM_DEMOS] PROGMEM = {
  prog_lander, prog_bounce, prog_circles, prog_lines, prog_sierpinski, prog_invaders, prog_gol,
  prog_cube, prog_mandel, prog_spiro, prog_advent
#ifdef ENABLE_TONES
  , prog_ode, prog_piano, prog_soundfx, prog_simon, prog_jukebox, prog_musicbox,
  prog_clock, prog_hangman, prog_hilo, prog_wordrain, prog_bricks, prog_worm, prog_artillery, prog_morse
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
static bool g_keyboard_found = false;   // set by setup() when the keyboard answers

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
  'P','O','I','N','T'+0x80,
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
#define FUNC_POINT   17
#ifdef ENABLE_EEPROM
#define FUNC_ESLOT   18
#define FUNC_ESIZE   19
#define FUNC_ELEN    20
#define FUNC_UNKNOWN 21
#else
#define FUNC_UNKNOWN 18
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
static const unsigned char ee_nocardMsg[] PROGMEM = "NO MEMORY CARD";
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
#ifdef ENABLE_EEPROM
static bool refresh_ecard(void);
static bool ee_failed(void);
#endif
#ifdef ENABLE_TONES
static void snd_on(unsigned int freq, unsigned int ms);
static void snd_check(void);
#else
#define snd_check()
#endif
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
  ERR_NOCARD,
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
  "DATA DOES NOT MATCH\0"
  "NO MEMORY CARD\0";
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
  // Every statement that runs comes from a line crunch() has turned into tokens
  // (DATA skips the raw rest of its line), so a statement that starts with a
  // letter is an assignment: comparing it with each keyword's spelling would
  // only waste about 1.5 ms per statement
  if(table == keywords && *txtpos >= 'A' && *txtpos <= 'Z') {
    table_index = KW_DEFAULT;
    return;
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
  if (!refresh_ecard()) FAIL(ERR_NOCARD);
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
  if (!refresh_ecard()) FAIL(ERR_NOCARD);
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
    if (ee_failed()) FAIL(ERR_NOCARD);
  }
  goto execnextline;

epartition:
  // EPARTITION    — reset to 1 slot (whole chip)
  // EPARTITION N  — repartition into N equal slots (erases all data)
  if (!refresh_ecard()) FAIL(ERR_NOCARD);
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
    if (ee_failed()) FAIL(ERR_NOCARD);
    outchar(NL);
    printnum(new_sc); printmsgNoNL(ee_slotsMsg);
    printnum(data_area / new_sc); printmsgNoNL(ee_eachMsg);
    line_terminator();
  }
  goto execnextline;

esave:
  {
    if (!refresh_ecard()) FAIL(ERR_NOCARD);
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
    if (ee_failed()) FAIL(ERR_NOCARD);   // the card was pulled out while saving
    goto warmstart;
  }

eload:
  if (!refresh_ecard()) FAIL(ERR_NOCARD);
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
  if (!refresh_ecard()) FAIL(ERR_NOCARD);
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
    if (ee_failed()) FAIL(ERR_NOCARD);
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
    if (!refresh_ecard()) {
      printmsg(ee_nocardMsg);
      goto run_next_statement;
    }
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

    if( freq <= 0 || duration <= 0 )
      TV.noTone();            // TONEW 0,ms is a rest
    else
      snd_on( freq, duration );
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
#ifdef ENABLE_FILEIO
      "SAVE stores. LOAD retrieves.";
#else
      "ESAVE stores. ELOAD retrieves.";
#endif
    static const char hp1[] PROGMEM =
      "== PROGRAM COMMANDS =======\n"
      "NEW          clear program\n"
      "RUN [line]   execute\n"
      "LIST [s[,e]] show lines\n"
      "EDIT n       change line n\n"
      "ESAVE/ELOAD/EPARTITION/EFORMAT\n"
#ifdef ENABLE_FILEIO
      "SAVE/LOAD f  SD card I/O\n"
      "CHAIN f      load f and run it\n"
#endif
      "STOP / END   halt\n"
      "BYE          system reset\n"
      "MEM          free memory\n"
#ifdef ENABLE_FILEIO
      "FILES        SD card listing\n"
#endif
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
      "PIXEL x,y [,v]  POINT(x,y)\n"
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
