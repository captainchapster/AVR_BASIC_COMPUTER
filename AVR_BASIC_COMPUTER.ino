////////////////////////////////////////////////////////////////////////////////
// 1284 BASIC — Single Chip Computer
// An extension of TinyBASIC Plus, optimised for the 1284 AVR chip
// Authors: Mike Field <hamster@snap.net.nz>, Scott Lawrence <yorgle@gmail.com>,
// Dan, Alex Higgins
// AI assistance from CLAUDE CODE & GEMINI
// See CHANGELOG.md for full version history.
////////////////////////////////////////////////////////////////////////////////

#define kVersion "v1.11"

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
// The colour video card (colour.ino) keeps its state in GPIOR0 too
#define COL_FITTED 0x02          // found on the system bus
#define COL_SCREEN 0x04          // it is the display: chosen at power-on (TVout is then never started)
// and so does the sound chip (sound.ino)
#define SND_FITTED 0x08          // found on the system bus at power-on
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
// the software FOR/GOSUB stack, and the 26 variables, and on the TV its picture:
// TV_FB_SIZE bytes at the bottom of it, with program_start above them. With the
// colour card as the display TVout never runs, and BASIC has those bytes too.
//
// IMPORTANT: kRamStaticUsage is NOT the "Global variables use X bytes" figure
// from the Arduino compiler — that number already includes program[] itself.
// kRamStaticUsage is simply: RAMEND - desired_program_array_size.
// It is chosen so that the remaining SRAM comfortably fits the C call stack
// and ISR stack frames.
//
// To recalibrate after changing libraries:
//   1. Boot and note the "N bytes free" BASIC message.
//   2. free = kRamSize - TV_FB_SIZE - STACK_SIZE - 27*VAR_SIZE - 26*STRING_SIZE (on the TV)
//   3. Adjust kRamStaticUsage until the reported free matches expectation.
//
// Current calibration (ATmega 1284p @ 16 MHz, 208x224 framebuffer, font6x8,
//   ENABLE_TONES, 26 string vars; ENABLE_FILEIO on takes kRamFileIO more):
//   TVout framebuffer: 26 bytes/row × 224 rows = 5824 bytes, in program[] (TV_FB_SIZE).
//   26 bytes/row (208px) is the hard limit at 16 MHz — 28+ bytes causes render_line3c to overrun
//   the 1024-cycle Timer1 period, locking out Timer0 ISR and breaking millis()/delay().
//   6799 bytes free without ENABLE_FILEIO, 5699 with it, on the TV;
//   12624 and 11524 with the colour card as the display
#define kRamStaticUsage 3013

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
// The TV's picture, and the byte past it that TVout's scroll clears
#define TV_FB_SIZE (26u * 224u + 1u)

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
static const char demo1_name[] PROGMEM = "BOUNCING BALLS";
static const char demo2_name[] PROGMEM = "RAINDROPS";
static const char demo3_name[] PROGMEM = "KALEIDOSCOPE";
static const char demo4_name[] PROGMEM = "FRACTALS";
static const char demo5_name[] PROGMEM = "ALIEN RAID";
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
"10 REM LUNAR LANDER: 0-5 SET THE THRUST (SPACE IS FULL), THE ARROWS\n"
"20 REM PUSH YOU SIDEWAYS. LAND ON THE PAD, SLOW AND STRAIGHT DOWN.\n"
"30 REM X AND Y ARE IN 100THS OF A PIXEL, H AND V THE SPEEDS A FRAME.\n"
"35 REM U AND O ARE THE SCREEN'S SIZE, L ITS WIDTH IN 8-PIXEL STEPS, D THE COLUMN TO CENTRE ON\n"
"40 DIM G(33): SDEF 1,$3C,$7E,$DB,$FF,$7E,$24,$42,$81\n"
"50 SDEF 2,$18,$3C,$3C,$18,$18,$08,$00,$00: SDEF 3,$18,$18,$10,$00,$00,$00,$00,$00\n"
"60 RSEED MILLIS(): S=0: N=1: U=PIXW(): O=PIXH(): L=U/8: D=SCRW()/2\n"
"70 CLS: LOCATE 5,D-6: PRINT \"LUNAR LANDER\"\n"
"80 LOCATE 8,3: PRINT \"0-5     THRUST, SPACE IS FULL\"\n"
"90 LOCATE 9,3: PRINT \"ARROWS  PUSH LEFT AND RIGHT\"\n"
"100 LOCATE 12,3: PRINT \"LAND ON THE PAD WITH A SPEED\"\n"
"110 LOCATE 13,3: PRINT \"UNDER 5 AND A DRIFT UNDER 3.\"\n"
"120 LOCATE 14,3: PRINT \"EACH LEVEL HAS LESS FUEL.\"\n"
"130 X=U/2: SPRITE 1,X-4,140: SPRITE 2,X-4,148: LINE X-16,160,X+16,160\n"
"140 LOCATE SCRH()-4,D-7: PRINT \"PRESS ANY KEY\"\n"
"145 IF INKEY()=0 THEN 145\n"
"200 CLS: F=800-N*80: IF F<250 THEN F=250\n"
"210 G(0)=O-54+RND(40): FOR I=1 TO L: G(I)=G(I-1)+RND(29)-14\n"
"220 IF G(I)<O-84 THEN G(I)=O-84\n"
"230 IF G(I)>O-9 THEN G(I)=O-9\n"
"240 NEXT I\n"
"250 P=RND(L-6)+3: FOR I=P+1 TO P+3: G(I)=G(P): NEXT I\n"
"260 FOR I=0 TO L-1: LINE I*8,G(I),I*8+8,G(I+1): NEXT I\n"
"270 C=P*8: Y=G(P): LINE C,Y+1,C+24,Y+1: LINE C,Y,C,Y-3: LINE C+24,Y,C+24,Y-3\n"
"280 FOR I=1 TO 40: PIXEL RND(U),RND(O-109)+12: NEXT I\n"
"290 X=(RND(U-58)+20)*100: Y=1200: H=RND(41)-20: V=0: T=0: E=0: B=0\n"
"300 Q=X/100: R=Y/100: SPRITE 1,Q,R,2: GOSUB 900\n"
"310 M=MILLIS(): K=INKEY()\n"
"320 IF K>=48 AND K<=53 THEN T=K-48\n"
"330 IF K=32 THEN T=5\n"
"340 IF K=29 AND F>=4 THEN H=H-12: F=F-4: TONE 1500,15\n"
"350 IF K=28 AND F>=4 THEN H=H+12: F=F-4: TONE 1500,15\n"
"360 IF T>F THEN T=F\n"
"370 F=F-T: V=V+4-T*3: X=X+H: Y=Y+V\n"
"380 IF X<0 THEN X=0: H=0\n"
"390 IF X>U*100-900 THEN X=U*100-900: H=0\n"
"400 IF Y<1200 THEN Y=1200: V=0\n"
"410 SPRITE 1,Q,R,2: IF E THEN SPRITE E,Q,R+8,2\n"
"420 Q=X/100: R=Y/100: SPRITE 1,Q,R,2: E=0\n"
"430 IF T THEN E=2+B%2: SPRITE E,Q,R+8,2: TONE 40+RND(20)+T*12,80\n"
"440 I=Q/8: A=G(I)+(G(I+1)-G(I))*(Q%8)/8\n"
"450 I=(Q+7)/8: C=G(I)+(G(I+1)-G(I))*((Q+7)%8)/8: IF C<A THEN A=C\n"
"460 IF R+8>=A THEN 600\n"
"470 B=B+1: IF B%3=0 THEN GOSUB 900\n"
"480 IF MILLIS()-M<50 THEN 480\n"
"490 GOTO 310\n"
"600 IF E THEN SPRITE E,Q,R+8,2\n"
"610 NOTONE: GOSUB 900\n"
"620 IF Q>=P*8 AND Q+7<=P*8+24 AND V<=50 AND ABS(H)<=30 THEN 700\n"
"630 SPRITE 1,Q,R,2: Z=Q+4: W=R+4\n"
"640 FOR I=1 TO 14: CIRCLE Z,W,I,2: TONE 40+RND(90),40: DELAY 20: CIRCLE Z,W,I,2: NEXT I\n"
"650 FOR I=1 TO 12: PIXEL Z+RND(25)-12,W+RND(9)-6: NEXT I: TONEW 70,500\n"
"660 LOCATE 4,D-6: PRINT \"YOU CRASHED!\": IF V>50 THEN LOCATE 5,D-9: PRINT \"TOO FAST BY \";(V-50)/10+1\n"
"670 LOCATE 7,D-8: PRINT \"PLAY AGAIN? Y/N\"\n"
"680 K=INKEY(): IF K=121 THEN S=0: N=1: GOTO 200\n"
"690 IF K<>110 THEN 680\n"
"695 CLS: END\n"
"700 A=F+(50-V)*5: S=S+A\n"
"710 LOCATE 4,D-10: PRINT \"THE EAGLE HAS LANDED\"\n"
"720 FOR I=0 TO 4: TONEW 523+I*131,90: NEXT I: TONEW 1047,300\n"
"730 LOCATE 6,D-11: PRINT \"+\";A;\" POINTS   SCORE \";S\n"
"740 LOCATE 8,D-10: PRINT \"ANY KEY: LEVEL \";N+1\n"
"750 IF INKEY()=0 THEN 750\n"
"760 N=N+1: GOTO 200\n"
"900 LOCATE 0,0: PRINT \"L\";N;\" FUEL \";F;\" \": LOCATE 0,13: PRINT \"SPEED \";V/10;\" DRIFT \";ABS(H)/10;\"  \";: RETURN\n";

static const char prog_bounce[] PROGMEM =
"10 REM BOUNCING BALLS: EACH BALL PLAYS ITS OWN NOTE WHEN IT HITS THE\n"
"20 REM FLOOR, SO THEY MAKE A TUNE. SPACE KICKS THEM UP, ESC STOPS.\n"
"30 REM X AND Y ARE IN 16THS OF A PIXEL, H AND V THE SPEEDS A FRAME.\n"
"35 REM E AND G ARE THE RIGHT WALL AND THE FLOOR, FOR THE SCREEN IN USE.\n"
"40 DIM X(5): DIM Y(5): DIM H(5): DIM V(5): DIM F(5)\n"
"50 SDEF 1,$3C,$7E,$DF,$BF,$FF,$FF,$7E,$3C\n"
"60 FOR I=0 TO 4: READ F(I): NEXT I\n"
"70 DATA 523,587,659,784,880\n"
"80 U=PIXW(): O=PIXH(): E=(U-8)*16: G=(O-16)*16\n"
"85 CLS: RSEED MILLIS(): LINE 0,O-7,U-1,O-7: LINE 0,O-5,U-1,O-5\n"
"90 LOCATE 0,0: PRINT \"BOUNCING BALLS      SPACE: KICK\";\n"
"100 FOR I=0 TO 4: X(I)=(I*(U-48)/4+16)*16: Y(I)=(30+RND(60))*16\n"
"110 H(I)=RND(41)-20: V(I)=0: SPRITE 1,X(I)/16,Y(I)/16,2: NEXT I\n"
"200 T=MILLIS(): K=INKEY()\n"
"210 FOR I=0 TO 4\n"
"220 A=X(I): B=Y(I): W=V(I)+5: P=A+H(I): Q=B+W\n"
"230 IF P<0 OR P>E THEN H(I)=-H(I): P=A: TONE 200,8\n"
"240 IF Q>G THEN Q=G: W=-W*7/8: TONE F(I),60: IF W>-50 THEN W=-100-RND(40)\n"
"250 IF K=32 THEN W=-110-RND(40): H(I)=RND(41)-20\n"
"260 X(I)=P: Y(I)=Q: V(I)=W: A=A/16: B=B/16: C=P/16: D=Q/16\n"
"270 IF C<>A OR D<>B THEN SPRITE 1,A,B,2: SPRITE 1,C,D,2\n"
"290 NEXT I\n"
"300 IF MILLIS()-T<30 THEN 300\n"
"310 GOTO 200\n";

static const char prog_circles[] PROGMEM =
"10 REM RAINDROPS: DROPS LAND ON A POND AND THEIR RIPPLES SPREAD.\n"
"20 REM UP TO 5 AT ONCE: X(),Y() THE CENTRE, R() THE SIZE NOW, M() THE\n"
"30 REM SIZE IT GROWS TO (0 IS A FREE SLOT). ANY KEY STOPS.\n"
"40 DIM X(6): DIM Y(6): DIM R(6): DIM M(6): DIM F(8)\n"
"50 FOR I=0 TO 7: READ F(I): NEXT I\n"
"60 DATA 1047,1175,1319,1568,1760,2093,2349,2637\n"
"70 CLS: RSEED MILLIS(): U=PIXW()-18: V=PIXH()-34\n"
"80 LOCATE SCRH()-1,0: PRINT \"RAINDROPS          ANY KEY STOPS\";\n"
"100 T=MILLIS()\n"
"110 FOR I=0 TO 4\n"
"120 IF M(I)=0 THEN 170\n"
"130 A=R(I): C=X(I): D=Y(I): CIRCLE C,D,A,2: IF A>6 THEN CIRCLE C,D,A-6,2\n"
"140 A=A+2: IF A>M(I) THEN M(I)=0: GOTO 180\n"
"150 R(I)=A: CIRCLE C,D,A,2: IF A>6 THEN CIRCLE C,D,A-6,2\n"
"160 GOTO 180\n"
"170 IF RND(12)=0 THEN X(I)=RND(U)+9: Y(I)=RND(V)+9: R(I)=1: M(I)=12+RND(30): CIRCLE X(I),Y(I),1,2: TONE F(RND(8)),12\n"
"180 NEXT I\n"
"190 IF INKEY()<>0 THEN CLS: END\n"
"200 IF MILLIS()-T<50 THEN 200\n"
"210 GOTO 100\n";

static const char prog_lines[] PROGMEM =
"10 REM KALEIDOSCOPE: A LINE WHOSE ENDS BOUNCE ROUND THE SCREEN, DRAWN\n"
"20 REM FOUR TIMES, MIRRORED. THE LAST 12 STAY: A()...D() REMEMBER THEM,\n"
"30 REM AND THE OLDEST IS DRAWN AGAIN TO RUB IT OUT. ANY KEY STOPS.\n"
"35 REM X,Y IS THE CENTRE OF THE SCREEN; THE ENDS GO OUT TO L ACROSS AND M DOWN.\n"
"40 DIM A(12): DIM B(12): DIM C(12): DIM D(12): DIM F(5)\n"
"50 FOR I=0 TO 4: READ F(I): NEXT I\n"
"55 DATA 392,440,523,587,659\n"
"60 CLS: RSEED MILLIS(): P=RND(100): Q=RND(100): R=RND(100): S=RND(100)\n"
"65 X=PIXW()/2: Y=PIXH()/2-4: L=X-1: M=Y-1\n"
"70 E=3: K=2: G=-2: H=3: N=0\n"
"80 LOCATE SCRH()-1,0: PRINT \"KALEIDOSCOPE       ANY KEY STOPS\";\n"
"100 T=MILLIS(): I=N%12\n"
"110 IF N>=12 THEN U=A(I): V=B(I): W=C(I): Z=D(I): GOSUB 500\n"
"120 P=P+E: Q=Q+K: R=R+G: S=S+H\n"
"130 IF P<0 OR P>L THEN E=-E: P=P+E*2: TONE F(RND(5)),30\n"
"140 IF Q<0 OR Q>M THEN K=-K: Q=Q+K*2\n"
"150 IF R<0 OR R>L THEN G=-G: R=R+G*2: TONE F(RND(5))*2,30\n"
"160 IF S<0 OR S>M THEN H=-H: S=S+H*2\n"
"170 A(I)=P: B(I)=Q: C(I)=R: D(I)=S: U=P: V=Q: W=R: Z=S: GOSUB 500\n"
"180 N=N+1: IF N%300=0 THEN E=SGN(E)*(RND(4)+1): K=SGN(K)*(RND(4)+1): G=SGN(G)*(RND(4)+1): H=SGN(H)*(RND(4)+1)\n"
"190 IF INKEY()<>0 THEN CLS: END\n"
"200 IF MILLIS()-T<40 THEN 200\n"
"210 GOTO 100\n"
"500 LINE L-U,M-V,L-W,M-Z,2: LINE X+U,M-V,X+W,M-Z,2\n"
"510 LINE L-U,Y+V,L-W,Y+Z,2: LINE X+U,Y+V,X+W,Y+Z,2: RETURN\n";

static const char prog_sierpinski[] PROGMEM =
"10 REM FRACTALS BY THE CHAOS GAME: JUMP PART OF THE WAY TO A CORNER\n"
"20 REM PICKED AT RANDOM, PLOT A DOT, AND AGAIN, THOUSANDS OF TIMES.\n"
"30 REM THE FERN HAS FOUR RULES, ONE PICKED EACH TIME; X AND Y IN 100THS.\n"
"35 REM Z IS THE SCREEN'S MIDDLE, O ITS HEIGHT; E IS THE PENTAGONS' SIZE, G SCALES THE FERN.\n"
"40 DIM A(5): DIM B(5): DIM C(3): DIM D(3): RSEED MILLIS(): W=1\n"
"45 Z=PIXW()/2: O=PIXH(): E=(O-24)/2: G=5+(O<224)\n"
"50 FOR I=0 TO 4: A(I)=Z+SIN(I*72)*(E*72/100)/100: B(I)=O/2+2-COS(I*72)*E/100: NEXT I\n"
"60 C(0)=Z: D(0)=14: C(1)=Z-83: D(1)=O-12: C(2)=Z+83: D(2)=O-12\n"
"100 CLS: K=0: LOCATE SCRH()-1,0: ON W GOSUB 810,820,830\n"
"110 ON W GOSUB 200,300,400\n"
"120 IF K THEN 160\n"
"130 TONEW 784,90: TONEW 1047,90: TONEW 1568,250\n"
"140 LOCATE SCRH()-1,SCRW()-12: PRINT \"KEY: NEXT\";\n"
"150 K=INKEY(): IF K=0 THEN 150\n"
"160 W=W%3+1: GOTO 100\n"
"200 X=Z: Y=O/2-2: FOR J=1 TO 20: FOR I=1 TO 300: R=RND(3)\n"
"210 X=(X+C(R))/2: Y=(Y+D(R))/2: PIXEL X,Y: NEXT I\n"
"220 K=INKEY(): IF K THEN J=20\n"
"230 NEXT J: RETURN\n"
"300 X=Z: Y=O/2-2: FOR J=1 TO 24: FOR I=1 TO 300: R=RND(5)\n"
"310 X=X+(A(R)-X)*62/100: Y=Y+(B(R)-Y)*62/100: PIXEL X,Y: NEXT I\n"
"320 K=INKEY(): IF K THEN J=24\n"
"330 NEXT J: RETURN\n"
"400 X=0: Y=0: FOR J=1 TO 25: FOR I=1 TO 300: R=RND(100)\n"
"410 IF R<85 THEN U=X*17/20+Y/25: V=Y*17/20-X/25+160 ELSE GOSUB 480\n"
"420 X=U: Y=V: PIXEL Z-3+X/7,O-10-Y/G: NEXT I\n"
"430 K=INKEY(): IF K THEN J=25\n"
"440 NEXT J: RETURN\n"
"480 IF R<92 THEN U=X/5-Y*13/50: V=X*23/100+Y*11/50+160: RETURN\n"
"490 IF R<99 THEN U=Y*7/25-X*3/20: V=X*13/50+Y*6/25+44: RETURN\n"
"495 U=0: V=Y*4/25: RETURN\n"
"810 PRINT \"SIERPINSKI TRIANGLE\";: RETURN\n"
"820 PRINT \"PENTAGONS\";: RETURN\n"
"830 PRINT \"FERN\";: RETURN\n";

static const char prog_invaders[] PROGMEM =
"10 REM ALIEN RAID: ARROWS (OR A AND D) MOVE, SPACE FIRES.\n"
"20 REM A(R) HOLDS ROW R'S ALIENS AS BITS, 1 FOR EACH ONE LEFT; P(J)=1,2,4..\n"
"30 REM ONE ROW STEPS EACH FRAME, SO THE RANKS RIPPLE. H AND M ARE THE\n"
"40 REM LEFT AND RIGHT COLUMNS STILL STANDING, FOR THE EDGES.\n"
"45 REM THE SHIP IS 20 PIXELS UP FROM THE BOTTOM OF THE SCREEN: PIXH()-20.\n"
"50 DIM A(3): DIM X(3): DIM Y(3): DIM F(3): DIM P(6)\n"
"60 P(0)=1: FOR I=1 TO 5: P(I)=P(I-1)*2: NEXT I\n"
"70 SDEF 1,$18,$3C,$7E,$DB,$FF,$24,$5A,$81: SDEF 2,$18,$3C,$7E,$DB,$FF,$5A,$81,$42\n"
"80 SDEF 3,$3C,$7E,$99,$FF,$FF,$66,$C3,$81: SDEF 4,$3C,$7E,$99,$FF,$FF,$66,$66,$24\n"
"90 SDEF 5,$10,$38,$38,$7C,$FE,$FE,$FE,$00: SDEF 6,$92,$54,$00,$C6,$00,$54,$92,$00\n"
"100 D=SCRW()/2: X=(D-3)*PIXW()/SCRW()-14: CLS: LOCATE 4,D-5: PRINT \"ALIEN RAID\"\n"
"110 SPRITE 1,X,62: LOCATE 8,D-3: PRINT \"30 POINTS\"\n"
"120 SPRITE 3,X,78: LOCATE 10,D-3: PRINT \"20 AND 10\"\n"
"130 LOCATE 14,4: PRINT \"ARROWS OR A AND D: MOVE\"\n"
"140 LOCATE 15,4: PRINT \"SPACE: FIRE\"\n"
"150 LOCATE 19,D-8: PRINT \"PRESS ANY KEY\"\n"
"160 IF INKEY()=0 THEN 160\n"
"170 RSEED MILLIS(): S=0: L=3: W=0: P=PIXW()/2-4\n"
"180 CLS: LINE 0,PIXH()-11,PIXW()-1,PIXH()-11: GOSUB 900\n"
"190 Y=W*6: IF Y>48 THEN Y=48\n"
"200 FOR I=0 TO 2: A(I)=63: X(I)=30: Y(I)=22+I*14+Y: F(I)=0\n"
"210 FOR J=0 TO 5: SPRITE 1+(I>0)*2,30+J*16,Y(I),2: NEXT J: NEXT I\n"
"220 N=18: H=0: M=5: D=3: R=0: G=0: C=0: E=0: SPRITE 5,P,PIXH()-20,2\n"
"300 T=MILLIS(): K=INKEY()\n"
"310 IF (K=29 OR K=97) AND P>3 THEN SPRITE 5,P,PIXH()-20,2: P=P-4: SPRITE 5,P,PIXH()-20,2\n"
"320 IF (K=28 OR K=100) AND P<PIXW()-12 THEN SPRITE 5,P,PIXH()-20,2: P=P+4: SPRITE 5,P,PIXH()-20,2\n"
"330 IF K=32 AND C=0 THEN B=P+3: C=PIXH()-26: LINE B,C,B,C+3,2: TONE 1400,25\n"
"340 IF C THEN GOSUB 600\n"
"350 IF E THEN GOSUB 800\n"
"360 IF E=0 AND RND(9+16/(W+1))=0 THEN GOSUB 750\n"
"370 IF R=0 THEN G=0: TONE 70+F(0)*12,40: IF X(0)+H*16+D<2 OR X(0)+M*16+7+D>PIXW()-3 THEN D=-D: G=1\n"
"380 GOSUB 500: R=(R+1)%3\n"
"390 IF L<=0 THEN 950\n"
"400 IF N=0 THEN 980\n"
"410 IF MILLIS()-T<25 THEN 410\n"
"420 GOTO 300\n"
"500 O=A(R): V=X(R): Z=Y(R): X=V+D: Y=Z: IF G THEN X=V: Y=Z+8\n"
"510 A=1+F(R)+(R>0)*2: F(R)=1-F(R): F=1+F(R)+(R>0)*2: X(R)=X: Y(R)=Y\n"
"520 IF O=0 THEN RETURN\n"
"530 IF Y>=PIXH()-28 THEN L=0\n"
"540 FOR J=H TO M: IF O AND P(J) THEN SPRITE A,V+J*16,Z,2: SPRITE F,X+J*16,Y,2\n"
"550 NEXT J: RETURN\n"
"600 LINE B,C,B,C+3,2: C=C-6: IF C<10 THEN C=0: RETURN\n"
"610 Q=9: FOR I=0 TO 2: IF C<=Y(I)+7 AND C+3>=Y(I) THEN Q=I\n"
"620 NEXT I: IF Q=9 THEN LINE B,C,B,C+3,2: RETURN\n"
"630 I=Q: Q=B-X(I): J=Q/16: IF Q<0 OR Q%16>7 OR J>5 THEN LINE B,C,B,C+3,2: RETURN\n"
"640 IF (A(I) AND P(J))=0 THEN LINE B,C,B,C+3,2: RETURN\n"
"650 C=0: A(I)=A(I)-P(J): N=N-1: S=S+(3-I)*10: Q=X(I)+J*16\n"
"660 SPRITE 1+F(I)+(I>0)*2,Q,Y(I),2: SPRITE 6,Q,Y(I),2: TONE 150,60\n"
"670 DELAY 25: SPRITE 6,Q,Y(I),2: GOSUB 900\n"
"700 O=A(0) OR A(1) OR A(2): IF O=0 THEN RETURN\n"
"710 H=0: WHILE (O AND P(H))=0: H=H+1: WEND\n"
"720 M=5: WHILE (O AND P(M))=0: M=M-1: WEND: RETURN\n"
"750 I=RND(3): J=RND(6): IF (A(I) AND P(J))=0 THEN RETURN\n"
"760 U=X(I)+J*16+3: E=Y(I)+9: LINE U,E,U,E+3,2: RETURN\n"
"800 LINE U,E,U,E+3,2: E=E+4: IF E>PIXH()-16 THEN E=0: RETURN\n"
"810 IF E+3>=PIXH()-20 AND U>=P AND U<=P+7 THEN 850\n"
"820 LINE U,E,U,E+3,2: RETURN\n"
"850 E=0: L=L-1: GOSUB 900\n"
"860 FOR I=1 TO 6: SPRITE 5,P,PIXH()-20,2: TONE 60+RND(150),70: DELAY 70: NEXT I\n"
"870 DELAY 400: RETURN\n"
"900 LOCATE 0,0: PRINT \"ALIEN RAID  SCORE \";S;\"  LIVES \";L;\" \";: RETURN\n"
"950 D=SCRW()/2: LOCATE 12,D-5: PRINT \"GAME OVER\": TONEW 300,150: TONEW 200,150: TONEW 120,400\n"
"960 LOCATE 14,D-8: PRINT \"PLAY AGAIN? Y/N\"\n"
"970 K=INKEY(): IF K=121 THEN 170\n"
"975 IF K<>110 THEN 970\n"
"977 CLS: END\n"
"980 FOR I=0 TO 4: TONEW 523+I*131,70: NEXT I\n"
"990 W=W+1: GOTO 180\n";

static const char prog_gol[] PROGMEM =
"10 REM GAME OF LIFE, 30 X 24. EACH ROW IS TWO WORDS OF 15 CELLS, ONE BIT\n"
"20 REM EACH, SO ONE SUM DOES 15 CELLS. XOR IS (A OR B)-(A AND B).\n"
"30 REM W() AND E() ARE THE ROWS MOVED ONE CELL, FOR THE NEIGHBOURS LEFT AND\n"
"40 REM RIGHT; S() AND K() ARE THE ONES AND TWOS OF EACH CELL PLUS THOSE TWO.\n"
"50 REM ROW R, WORD J IS AT 2*R+J+2. SPACE: NEW START. ESC STOPS.\n"
"55 REM R IS THE GRID'S LEFT EDGE AND J THE HEIGHT OF A ROW: 8, OR 6 ON A SHORTER SCREEN.\n"
"60 DIM G(52): DIM N(52): DIM W(52): DIM E(52): DIM S(52): DIM K(52)\n"
"70 R=(PIXW()-180)/2: J=8-2*(PIXH()<200): SDEF 1,$F8,$F8,$F8,$F8,$F8,$F8,$00,$00\n"
"75 IF J<8 THEN SDEF 1,$F8,$F8,$F8,$F8,$F8,$00,$00,$00\n"
"80 CLS: RSEED MILLIS(): BOX R-2,14,183,J*24+3\n"
"90 LOCATE 0,0: PRINT \"GAME OF LIFE         SPACE: NEW\";\n"
"100 FOR I=2 TO 49: G(I)=RND(32767) AND RND(32767): D=G(I): GOSUB 700: NEXT I\n"
"110 M=0: L=0\n"
"200 FOR I=2 TO 48 STEP 2: A=G(I): B=G(I+1)\n"
"210 W(I)=(A*2) AND 32767: W(I+1)=((B*2) AND 32767)+A/16384\n"
"220 E(I)=A/2+(B AND 1)*16384: E(I+1)=B/2: NEXT I\n"
"230 FOR I=2 TO 49: X=W(I): Y=G(I): Z=E(I): A=(X OR Y)-(X AND Y)\n"
"240 S(I)=(A OR Z)-(A AND Z): K(I)=(X AND Y) OR (A AND Z): NEXT I\n"
"300 FOR I=2 TO 49: X=W(I): Z=E(I): T=(X OR Z)-(X AND Z): D=X AND Z\n"
"310 A=S(I-2): U=S(I+2): C=K(I-2): F=K(I+2)\n"
"320 B=(A OR T)-(A AND T): P=(B OR U)-(B AND U): Q=(A AND T) OR (B AND U)\n"
"330 X=(C OR D)-(C AND D): Y=C AND D: Z=(F OR Q)-(F AND Q): V=F AND Q\n"
"340 H=(X OR Z)-(X AND Z): H=H-(H AND (Y OR V)): N(I)=H AND (P OR G(I)): NEXT I\n"
"400 O=0: FOR I=2 TO 49: B=N(I): A=G(I): D=(A OR B)-(A AND B): G(I)=B\n"
"410 IF D THEN O=O+1: GOSUB 700\n"
"420 NEXT I\n"
"430 M=M+1: LOCATE SCRH()-1,0: PRINT \"GENERATION \";M;\"  \";: TONE 90+O*12,25\n"
"440 IF O<4 THEN L=L+1 ELSE L=0\n"
"450 IF INKEY()=32 OR L>25 THEN 80\n"
"460 GOTO 200\n"
"700 X=(I%2)*90+R: Y=(I-2)/2*J+16\n"
"710 WHILE D: IF (D AND 15)=0 THEN D=D/16: X=X+24: GOTO 740\n"
"720 IF D AND 1 THEN SPRITE 1,X,Y,2\n"
"730 D=D/2: X=X+6\n"
"740 WEND: RETURN\n";

#ifdef ENABLE_TONES
static const char prog_ode[] PROGMEM =
"10 REM ODE TO JOY, FROM BEETHOVEN'S NINTH SYMPHONY (1824), AS SHEET MUSIC.\n"
"20 REM A NOTE IS ITS STEP ON THE STAFF (0 IS MIDDLE C, 2 THE BOTTOM LINE)\n"
"30 REM AND ITS LENGTH IN EIGHTHS. EACH LINE STARTS WITH ITS NUMBER OF NOTES.\n"
"40 DIM F(8): FOR I=0 TO 7: READ F(I): NEXT I\n"
"50 DATA 196,220,247,262,294,330,349,392\n"
"60 SDEF 1,$78,$FC,$FC,$FC,$78,$00,$00,$00: SDEF 2,$78,$CC,$84,$CC,$78,$00,$00,$00\n"
"65 REM R IS THE STAFF'S RIGHT END, E THE STEP FROM NOTE TO NOTE, G FROM STAFF TO STAFF\n"
"70 R=PIXW()-5: E=(PIXW()-20)/17: G=52-12*(PIXH()<224): CLS: LOCATE 0,1: PRINT \"ODE TO JOY   BEETHOVEN, 1824\";\n"
"80 LOCATE SCRH()-1,(SCRW()-13)/2: PRINT \"ANY KEY STOPS\";\n"
"90 GOSUB 500: FOR P=0 TO 3: B=P*G+48: GOSUB 600: X=14: READ N\n"
"100 FOR J=1 TO N: READ S,L: Y=B-(S-2)*3: GOSUB 650: X=X+E: NEXT J: NEXT P\n"
"200 GOSUB 500: FOR P=0 TO 3: B=P*G+48: X=14: READ N\n"
"210 FOR J=1 TO N: READ S,L: Y=B-(S-2)*3\n"
"220 BOX X-2,Y-5,9,10,2: TONEW F(S+3),L*140-25: BOX X-2,Y-5,9,10,2\n"
"230 IF INKEY() THEN CLS: END\n"
"240 DELAY 25: X=X+E: NEXT J: NEXT P: DELAY 800: GOTO 200\n"
"500 RESTORE: FOR I=0 TO 7: READ A: NEXT I: RETURN\n"
"600 FOR I=0 TO 4: LINE 4,B-I*6,R,B-I*6: NEXT I\n"
"610 LINE 4,B-24,4,B: LINE R,B-24,R,B: LINE R-2,B-24,R-2,B: RETURN\n"
"650 SPRITE 1+(L=4),X,Y-2: LINE X+5,Y-1,X+5,Y-15\n"
"660 IF L=1 THEN LINE X+5,Y-15,X+8,Y-11\n"
"670 IF L=3 THEN PIXEL X+8,Y\n"
"680 IF S<1 THEN LINE X-2,B+6,X+8,B+6\n"
"690 IF S<-1 THEN LINE X-2,B+12,X+8,B+12\n"
"695 RETURN\n"
"700 DATA 15,2,2,2,2,3,2,4,2,4,2,3,2,2,2,1,2,0,2,0,2,1,2,2,2,2,3,1,1,1,4\n"
"710 DATA 15,2,2,2,2,3,2,4,2,4,2,3,2,2,2,1,2,0,2,0,2,1,2,2,2,1,3,0,1,0,4\n"
"720 DATA 17,1,2,1,2,2,2,0,2,1,2,2,1,3,1,2,2,0,2,1,2,2,1,3,1,2,2,1,2,0,2,1,2,-3,4\n"
"730 DATA 15,2,2,2,2,3,2,4,2,4,2,3,2,2,2,1,2,0,2,0,2,1,2,2,2,1,3,0,1,0,4\n";

static const char prog_piano[] PROGMEM =
"10 REM PIANO WITH A RECORDER. M() GIVES THE NOTE FOR EACH LETTER KEY,\n"
"20 REM P() WHERE ITS KEY IS DRAWN. A RECORDING KEEPS EACH NOTE IN N()\n"
"30 REM (13 * OCTAVE + NOTE) AND IN D() THE 50THS OF A SECOND SINCE THE LAST.\n"
"40 CLS: DIM F(13): DIM M(26): DIM P(13): DIM N(200): DIM D(200)\n"
"50 FOR I=0 TO 12: READ F(I): NEXT I\n"
"60 DATA 262,277,294,311,330,349,370,392,415,440,466,494,523\n"
"70 FOR I=0 TO 25: READ M(I): NEXT I\n"
"80 DATA 1,0,0,5,4,6,8,10,0,12,13,0,0,0,0,0,0,0,3,7,11,0,2,0,9,0\n"
"90 FOR I=0 TO 12: READ P(I): NEXT I\n"
"100 DATA 12,27,36,51,60,84,99,108,123,132,147,156,180\n"
"105 REM H MOVES THE KEYBOARD ACROSS AND V UP, TO FIT THE SCREEN: 0 ON THE TV\n"
"106 H=(PIXW()-208)/2: V=20*(PIXH()<224)\n"
"110 LOCATE 0,13: PRINT \"PIANO\"\n"
"120 LOCATE 2,1: PRINT \"WHITE KEYS  A S D F G H J K\"\n"
"130 LOCATE 3,1: PRINT \"BLACK KEYS   W E   T Y U\"\n"
"140 LOCATE 4,1: PRINT \"OCTAVE 1 2 3   R RECORD  P PLAY\"\n"
"150 FOR I=0 TO 8: LINE H+8+I*24,70-V,H+8+I*24,180-V: NEXT I\n"
"160 LINE H+8,70-V,H+200,70-V: LINE H+8,180-V,H+200,180-V\n"
"170 FOR I=0 TO 5: IF I=2 THEN 190\n"
"180 X=H+25+I*24: FOR J=0 TO 14: LINE X+J,70-V,X+J,135-V: NEXT J\n"
"190 NEXT I\n"
"200 O=2: N$=\"C C#D D#E F F#G G#A A#B C \": Q=0: C=0: GOSUB 700\n"
"210 K=INKEY(): IF K=0 THEN 210\n"
"220 IF K>96 THEN K=K-32\n"
"230 IF K>48 AND K<52 THEN O=K-48: GOSUB 700: GOTO 210\n"
"240 IF K=82 THEN Q=1-Q: Z=MILLIS(): IF Q THEN C=0\n"
"250 IF K=82 THEN GOSUB 700: GOTO 210\n"
"260 IF K=80 AND Q=0 AND C>0 THEN GOSUB 800: GOTO 210\n"
"270 IF K<65 OR K>90 THEN 210\n"
"280 S=M(K-65)-1: IF S<0 THEN 210\n"
"290 IF Q AND C<200 THEN N(C)=S+O*13: D(C)=(MILLIS()-Z)/20: Z=MILLIS(): C=C+1: GOSUB 700\n"
"300 GOSUB 900: GOTO 210\n"
"700 LOCATE SCRH()-3,1: PRINT \"OCTAVE \";O;\"    \";: LOCATE SCRH()-3,14\n"
"710 IF Q THEN PRINT \"RECORDING \";C;\"   \";: RETURN\n"
"720 IF C THEN PRINT C;\" NOTES: P PLAYS\";: RETURN\n"
"730 PRINT \"                \";: RETURN\n"
"800 LOCATE SCRH()-3,14: PRINT \"PLAYING BACK    \";: Z=MILLIS(): L=O\n"
"810 FOR I=0 TO C-1: IF I THEN Z=Z+D(I)*20\n"
"820 IF MILLIS()-Z<0 THEN 820\n"
"830 S=N(I)%13: O=N(I)/13: GOSUB 900: IF INKEY() THEN I=C\n"
"840 NEXT I: O=L: GOSUB 700: RETURN\n"
"900 X=H+P(S): Y=150-V: W=16: IF P(S)%24<>12 THEN Y=100-V: W=10\n"
"910 BOX X,Y,W,20,2: BOX X+1,Y+1,W-2,18,2\n"
"920 LOCATE SCRH()-2,1: PRINT \"NOTE \";MID$(N$,S*2+1,2);\n"
"930 G=F(S): IF O=1 THEN G=G/2\n"
"940 IF O=3 THEN G=G*2\n"
"950 TONEW G,180: BOX X,Y,W,20,2: BOX X+1,Y+1,W-2,18,2: RETURN\n";

static const char prog_soundfx[] PROGMEM =
"10 W=PIXW(): H=PIXH(): G=14+3*(H<224): GOSUB 20: GOTO 90\n"
"15 REM W BY H IS THE SCREEN; THE PITCH IS PLOTTED F/G UP FROM ITS BOTTOM\n"
"20 CLS: LOCATE 0,9: PRINT \"SOUND EFFECTS\"\n"
"30 LOCATE 2,2: PRINT \"1 LASER       2 EXPLOSION\"\n"
"40 LOCATE 3,2: PRINT \"3 SIREN       4 COIN\"\n"
"50 LOCATE 4,2: PRINT \"5 POWER UP    6 JUMP\"\n"
"60 LOCATE 5,2: PRINT \"7 UFO         8 TELEPHONE\"\n"
"70 LOCATE 6,2: PRINT \"9 GAME OVER   0 ALL OF THEM\"\n"
"80 LOCATE 8,1: PRINT \"PITCH\": BOX 0,74,W-1,H-75: RETURN\n"
"90 K=INKEY(): IF K<48 OR K>57 THEN 90\n"
"95 IF K>48 THEN GOSUB 100: GOTO 90\n"
"97 FOR J=49 TO 57: K=J: GOSUB 100: DELAY 400: NEXT J: GOTO 90\n"
"100 GOSUB 20: LOCATE 8,7: PRINT \"- PLAYING\"\n"
"110 X=2: ON K-48 GOSUB 200,300,400,500,600,700,800,900,1000\n"
"120 NOTONE: LOCATE 8,7: PRINT \"         \": RETURN\n"
"190 ' play F for D ms and plot it\n"
"191 TONE F,D+40: X=X+2: IF X<W-3 THEN LINE X-1,H-4-F/G,X,H-4-F/G\n"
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
"10 REM SIMON: WATCH THE BUTTONS LIGHT UP, THEN PLAY THEM BACK WITH 1-4.\n"
"12 REM S() IS THE TUNE SO FAR, L ITS LENGTH, H THE BEST SCORE.\n"
"15 CLS: DIM S(100): DIM F(4): DIM X(4): DIM Y(4)\n"
"20 FOR I=0 TO 3: READ F(I),X(I),Y(I): NEXT I\n"
"25 FOR I=0 TO 3: X(I)=X(I)+(PIXW()-208)/2: Y(I)=Y(I)-16*(PIXH()<224): NEXT I\n"
"30 DATA 392,40,40,330,112,40,262,40,124,196,112,124\n"
"40 LOCATE 0,12: PRINT \"SIMON\"\n"
"50 FOR I=0 TO 3: BOX X(I),Y(I),60,60: LOCATE Y(I)/8+3,X(I)*SCRW()/PIXW()+4: PRINT I+1: NEXT I\n"
"60 R=SCRH(): LOCATE R-2,1: PRINT \"WATCH, THEN PRESS 1-4\"\n"
"70 L=0: RSEED MILLIS(): LOCATE R-1,1: PRINT \"                     \"\n"
"80 S(L)=RND(4): L=L+1: D=450-L*15: IF D<150 THEN D=150\n"
"90 GOSUB 400\n"
"100 DELAY 500\n"
"110 FOR I=0 TO L-1: B=S(I): GOSUB 300: DELAY D/3: NEXT I\n"
"120 FOR I=0 TO L-1\n"
"130 K=INKEY(): IF K<49 OR K>52 THEN 130\n"
"140 B=K-49: GOSUB 300\n"
"150 IF B<>S(I) THEN 200\n"
"160 NEXT I\n"
"170 IF L<100 THEN 80\n"
"200 LOCATE R-2,1: PRINT \"WRONG! SCORE \";L-1;\"         \"\n"
"205 IF L-1>H THEN H=L-1: GOSUB 400\n"
"210 TONEW 150,250: TONEW 110,600\n"
"220 LOCATE R-1,1: PRINT \"ANY KEY TO PLAY AGAIN\"\n"
"230 K=INKEY(): IF K=0 THEN 230\n"
"240 LOCATE R-2,1: PRINT \"WATCH, THEN PRESS 1-4       \": GOTO 70\n"
"300 ' light button B and play its note\n"
"310 FOR J=3 TO 29: BOX X(B)+J,Y(B)+J,60-J*2,60-J*2,2: NEXT J\n"
"320 TONEW F(B),D\n"
"330 FOR J=3 TO 29: BOX X(B)+J,Y(B)+J,60-J*2,60-J*2,2: NEXT J\n"
"340 RETURN\n"
"400 LOCATE 1,6: PRINT \"SCORE \";L-1;\"   BEST \";H;\"  \": RETURN\n";

static const char prog_jukebox[] PROGMEM =
"10 G=6+2*(PIXH()<224): CLS: LOCATE 0,13: PRINT \"JUKEBOX\"\n"
"15 REM A NOTE IS DRAWN F/G UP FROM 24 PIXELS ABOVE THE BOTTOM: G IS 6 ON THE TV\n"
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
"230 Y=PIXH()-24-F/G: W=L*5: IF X+W>PIXW()-1 THEN X=0: CLS\n"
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
"25 E=(PIXW()-16)/32: G=15-3*(PIXH()<224)\n"
"30 RSEED MILLIS(): P=5: B=0\n"
"40 IF B%32=0 THEN CLS: LOCATE 0,6: PRINT \"THE MUSIC MACHINE\": LOCATE SCRH()-1,4: PRINT \"MAKING UP A TUNE.  ESC STOPS\"\n"
"50 D=180: IF RND(5)=0 THEN D=360\n"
"60 P=P+RND(5)-2: IF P<0 THEN P=1\n"
"70 IF P>9 THEN P=8\n"
"80 IF B%8=7 THEN D=540: P=5: IF RND(2)=0 THEN P=0\n"
"90 X=(B%32)*E+10: Y=PIXH()-34-P*G\n"
"100 IF B%32>0 THEN LINE U,V,X,Y\n"
"110 CIRCLE X,Y,D/90: U=X: V=Y\n"
"120 TONEW F(P),D-30: DELAY 30\n"
"130 B=B+1: GOTO 40\n";
#endif

// Showpieces, games and type-ins added in v1.9
static const char demo_cube_name[] PROGMEM = "WIREFRAME CUBE";
static const char prog_cube[] PROGMEM =
"10 REM WIREFRAME CUBE: TURNS IN 3D USING SIN AND COS\n"
"15 REM L,M IS THE CENTRE; F AND E ARE THE SIZE ACROSS AND DOWN (THE TV'S PIXELS ARE WIDER)\n"
"20 CLS: DIM X(8): DIM Y(8): DIM P(8): DIM Q(8)\n"
"25 L=PIXW()/2: M=PIXH()/2-4: E=PIXH()*13/14: F=150: IF PIXH()<224 THEN F=E\n"
"30 LOCATE SCRH()-1,1: PRINT \"WIREFRAME CUBE   ARROWS: SPIN\";\n"
"40 A=0: B=20: G=6: H=4: N=0\n"
"100 C=COS(A): S=SIN(A): D=COS(B): Z=SIN(B)\n"
"110 FOR I=0 TO 3\n"
"120 U=(I AND 1)*70-35: V=(I/2 AND 1)*70-35\n"
"130 R=(U*C+35*S)/100: W=(U*S-35*C)/100\n"
"140 T=(V*D-W*Z)/100: W=(V*Z+W*D)/100\n"
"150 J=7-I: P(I)=X(I): Q(I)=Y(I): P(J)=X(J): Q(J)=Y(J)\n"
"160 X(I)=L+R*F/(W+200): Y(I)=M+T*E/(W+200)\n"
"170 X(J)=L-R*F/(200-W): Y(J)=M-T*E/(200-W)\n"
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
"35 REM W BY H BLOCKS; A BLOCK IS F/G ACROSS AND P/Q DOWN (THE TV'S PIXELS ARE WIDER)\n"
"40 CLS: M=16: T=0: E=0: L=MILLIS(): W=PIXW()/4: H=PIXH()/4\n"
"45 F=4: G=1: P=11: Q=4: IF H<56 THEN F=16: G=5: P=16: Q=5\n"
"50 FOR J=0 TO H-1: D=(J-H/2)*P/Q\n"
"60 FOR I=0 TO W-1: C=I*F/G-150: X=0: Y=0: N=0\n"
"70 IF ABS(X)>128 OR ABS(Y)>128 THEN 100\n"
"80 A=X*X/64: B=Y*Y/64: IF A+B>256 THEN 100\n"
"90 Y=X*Y/32+D: X=A-B+C: N=N+1: IF N<M THEN 70\n"
"100 IF N=M THEN BOX I*4,J*4,3,3: BOX I*4+1,J*4+1,1,1: GOTO 130\n"
"110 IF N>=6 THEN BOX I*4+1,J*4+1,1,1: GOTO 130\n"
"120 IF N>=4 THEN PIXEL I*4+1,J*4+1\n"
"130 NEXT I\n"
"140 E=E+MILLIS()-L: L=MILLIS(): T=T+E/1000: E=E%1000\n"
"150 NEXT J\n"
"160 LOCATE SCRH()-1,0: PRINT \"DRAWN IN \";T;\" SECONDS. ANY KEY\";\n"
"170 IF INKEY()=0 THEN 170\n"
"180 CLS\n";

static const char demo_spiro_name[] PROGMEM = "SPIROGRAPH";
static const char prog_spiro[] PROGMEM =
"10 REM SPIROGRAPH: A PEN IN A WHEEL THAT ROLLS ROUND INSIDE A RING\n"
"20 REM THE WHEEL TURNS A/B TIMES AS FAST AS IT GOES ROUND\n"
"25 REM L,M IS THE CENTRE; J AND K THE SIZE ACROSS AND DOWN (THE TV'S PIXELS ARE WIDER)\n"
"30 RSEED MILLIS(): L=PIXW()/2: M=PIXH()/2-4: J=72: K=100: IF PIXH()<224 THEN J=88: K=88\n"
"40 CLS: B=RND(8)+2: A=RND(2*B-1)+1: IF A=B THEN 40\n"
"50 P=RND(40)+30: Q=RND(90-P)+10: S=4\n"
"60 G=A: H=B: WHILE H: R=G%H: G=H: H=R: WEND\n"
"70 E=360*B/G: T=0: N=0: V=0: GOSUB 200\n"
"80 LOCATE SCRH()-1,0: PRINT \"SPIROGRAPH \";A;\":\";B;\"  KEY: NEXT\";\n"
"90 U=X: W=Y: T=T+S: N=N+S*A: IF N>=360*B THEN N=N-360*B\n"
"100 V=N/B: GOSUB 200: LINE U,W,X,Y\n"
"110 IF INKEY() THEN 40\n"
"120 IF T<E THEN 90\n"
"130 F=MILLIS()\n"
"140 IF INKEY() THEN 40\n"
"150 IF MILLIS()-F<4000 THEN 140\n"
"160 GOTO 40\n"
"200 X=L+(P*COS(T)+Q*COS(V))/100*J/100\n"
"210 Y=M+(P*SIN(T)-Q*SIN(V))/100*K/100: RETURN\n";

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
"800 PRINT \"GO NORTH (N), S, E, W, UP, DOWN\"\n"
"810 PRINT \"LOOK, INV, GET, DROP, OPEN,\": PRINT \"LIGHT, QUIT. TWO WORDS AT MOST.\": GOTO 200\n"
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
"1060 PRINT \"A DRIPPING SEA CAVE. AN OLD\": PRINT \"CHEST SITS ON THE SAND, \";\n"
"1065 IF O THEN PRINT \"OPEN.\" ELSE PRINT \"SHUT.\"\n"
"1070 RETURN\n"
"1100 IF I=1 THEN PRINT \"A LANTERN\";\n"
"1110 IF I=2 THEN PRINT \"A RUSTY KEY\";\n"
"1120 IF I=3 THEN PRINT \"A CAN OF OIL\";\n"
"1130 RETURN\n";

#ifdef ENABLE_TONES
static const char demo_clock_name[] PROGMEM = "CLOCK";
static const char prog_clock[] PROGMEM =
"10 REM CLOCK: THE TIME FROM THE CLOCK CHIP (REV 2). WITHOUT ONE\n"
"20 REM IT ASKS FOR THE TIME AND COUNTS MILLIS() FROM THEN\n"
"30 CLS: PRINT \"ANALOGUE CLOCK\": PRINT\n"
"40 K=HOUR()>=0: IF K THEN H=HOUR(): M=MINUTE(): S=SECOND(): GOTO 60\n"
"45 INPUT \"HOUR (0-23)\"; H: INPUT \"MINUTE (0-59)\"; M: S=0\n"
"50 IF H<0 OR H>23 OR M<0 OR M>59 THEN 45\n"
"60 CLS: R=100: P=PIXW()/2: Q=PIXH()/2-4: Z=(PIXH()-24)/2: G=Z*72/100: IF PIXH()<224 THEN G=Z\n"
"70 REM THE FACE: P,Q THE CENTRE, G ACROSS AND Z DOWN. ON THE TV 72 ACROSS FOR 100 DOWN LOOKS ROUND\n"
"80 FOR I=0 TO 360 STEP 6: X=P+SIN(I)*G/100: Y=Q-COS(I)*Z/100\n"
"90 IF I THEN LINE U,W,X,Y\n"
"100 U=X: W=Y: NEXT I\n"
"110 FOR I=0 TO 330 STEP 30: L=88: IF I%90=0 THEN L=80\n"
"120 LINE P+SIN(I)*L/100*G/100,Q-COS(I)*L/100*Z/100,P+SIN(I)*94/100*G/100,Q-COS(I)*94/100*Z/100\n"
"130 NEXT I\n"
"140 T=MILLIS(): A=0: B=0: C=0: D=0: E=0: F=0: N=0\n"
"150 REM ERASE THE OLD HANDS, THEN DRAW THE NEW ONES\n"
"160 IF N THEN LINE P,Q,A,B,0: LINE P,Q,C,D,0: LINE P,Q,E,F,0\n"
"170 I=S*6: A=P+SIN(I)*78/100*G/100: B=Q-COS(I)*78/100*Z/100\n"
"180 I=M*6+S/10: C=P+SIN(I)*70/100*G/100: D=Q-COS(I)*70/100*Z/100\n"
"190 I=H%12*30+M/2: E=P+SIN(I)*45/100*G/100: F=Q-COS(I)*45/100*Z/100\n"
"200 LINE P,Q,E,F: LINE P,Q,C,D: LINE P,Q,A,B: N=1\n"
"210 LOCATE SCRH()-1,(SCRW()-8)/2: IF H<10 THEN PRINT \"0\";\n"
"220 PRINT H;\":\";: IF M<10 THEN PRINT \"0\";\n"
"230 PRINT M;\":\";: IF S<10 THEN PRINT \"0\";\n"
"240 PRINT S;\n"
"250 TONE 1800,4: IF K THEN 300\n"
"260 IF MILLIS()-T<1000 THEN 260\n"
"270 T=T+1000: S=S+1: IF S<60 THEN 160\n"
"280 S=0: M=M+1: IF M<60 THEN 160\n"
"290 M=0: H=(H+1)%24: GOTO 160\n"
"300 IF SECOND()=S THEN 300\n"
"310 H=HOUR(): M=MINUTE(): S=SECOND(): GOTO 160\n";

static const char demo_hangman_name[] PROGMEM = "HANGMAN";
static const char prog_hangman[] PROGMEM =
"10 REM HANGMAN: GUESS THE WORD ONE LETTER AT A TIME\n"
"20 REM F(K) IS 1 ONCE LETTER K (0=A) HAS BEEN TRIED\n"
"30 DIM F(26): RSEED MILLIS()\n"
"40 RESTORE: READ C: FOR I=0 TO RND(C): READ W$: NEXT I\n"
"45 REM Z IS THE SCREEN'S HEIGHT IN ROWS; D MOVES THE GALLOWS ACROSS ON A WIDER SCREEN\n"
"50 CLS: FOR I=0 TO 25: F(I)=0: NEXT I: B=0: G$=\"\": Z=SCRH(): D=PIXW()-208\n"
"60 LOCATE 1,1: PRINT \"HANGMAN\": LOCATE 3,1: PRINT \"TYPE A LETTER\"\n"
"70 LINE D+110,150,D+200,150: LINE D+130,150,D+130,20: LINE D+130,20,D+175,20\n"
"80 LINE D+175,20,D+175,32: LINE D+130,40,D+150,20\n"
"100 LOCATE Z-7,1: R=0: FOR I=1 TO LEN(W$): K=ASC(MID$(W$,I,1))-65\n"
"110 IF F(K) THEN PRINT CHR$(K+65);\" \"; ELSE PRINT \"_ \";: R=R+1\n"
"120 NEXT I\n"
"130 LOCATE Z-5,1: PRINT \"MISSES: \";G$\n"
"140 IF R=0 THEN 400\n"
"150 IF B=6 THEN 450\n"
"200 K=INKEY(): IF K<97 OR K>122 THEN 200\n"
"210 K=K-97: IF F(K) THEN TONE 150,80: GOTO 200\n"
"220 F(K)=1: H=0: FOR I=1 TO LEN(W$): IF ASC(MID$(W$,I,1))-65=K THEN H=1\n"
"230 NEXT I\n"
"240 IF H THEN TONE 880,60: GOTO 100\n"
"250 B=B+1: G$=G$+CHR$(K+65): TONE 110,200\n"
"260 ON B GOSUB 300,310,320,330,340,350: GOTO 100\n"
"300 CIRCLE D+175,42,10: RETURN\n"
"310 LINE D+175,52,D+175,95: RETURN\n"
"320 LINE D+175,62,D+160,80: RETURN\n"
"330 LINE D+175,62,D+190,80: RETURN\n"
"340 LINE D+175,95,D+163,122: RETURN\n"
"350 LINE D+175,95,D+187,122: RETURN\n"
"400 LOCATE Z-3,1: PRINT \"WELL DONE!\"\n"
"410 FOR I=0 TO 3: TONEW 523+I*131,120: NEXT I: GOTO 500\n"
"450 LOCATE Z-7,1: FOR I=1 TO LEN(W$): PRINT MID$(W$,I,1);\" \";: NEXT I\n"
"460 LOCATE Z-3,1: PRINT \"UNLUCKY! THE WORD WAS \";W$\n"
"470 TONEW 196,300: TONEW 147,500\n"
"500 LOCATE Z-2,1: PRINT \"PLAY AGAIN? Y/N\"\n"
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
"20 RSEED MILLIS(): E=PIXW()-8\n"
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
"240 LOCATE SCRH()-2,0: PRINT \"PLAY AGAIN? Y/N\"\n"
"250 K=INKEY(): IF K=121 THEN 30\n"
"260 IF K<>110 THEN 250\n"
"270 CLS: END\n"
"300 REM THE BAR: 2 PIXELS FOR EACH NUMBER, LIT FROM L TO H\n"
"310 FOR Y=150 TO 157: LINE 4,Y,E+3,Y,0: LINE 3+L*E/100,Y,4+H*E/100,Y: NEXT Y\n"
"320 LOCATE 21,0: PRINT \"  1\";: LOCATE 21,SCRW()-4: PRINT \"100\"\n"
"330 LOCATE 17,0: PRINT \"IT IS FROM \";L;\" TO \";H;\"        \": RETURN\n";

static const char demo_wordrain_name[] PROGMEM = "WORD RAIN";
static const char prog_wordrain[] PROGMEM =
"10 REM WORD RAIN: TYPE EACH WORD BEFORE IT HITS THE GROUND\n"
"20 REM IT FALLS FASTER WITH EVERY WORD YOU GET\n"
"30 RSEED MILLIS(): RESTORE: READ N: B$=\"                \"\n"
"40 CLS: S=0: V=3: D=700: LINE 0,PIXH()-5,PIXW()-1,PIXH()-5: GOSUB 450: GOSUB 500\n"
"100 K=INKEY(): IF K=0 THEN 150\n"
"110 IF K<>ASC(MID$(W$,P+1,1))+32 THEN TONE 110,40: GOTO 150\n"
"120 P=P+1: TONE 1400,8: GOSUB 400: IF P=LEN(W$) THEN 300\n"
"150 IF MILLIS()-T<D THEN 100\n"
"160 T=T+D: LOCATE R,Q: PRINT LEFT$(B$,LEN(W$));: R=R+1\n"
"170 IF R=SCRH()-1 THEN 350\n"
"180 GOSUB 400: GOTO 100\n"
"300 S=S+LEN(W$): LOCATE R,Q: PRINT LEFT$(B$,LEN(W$));\n"
"310 TONEW 880,40: TONEW 1320,60: D=D-25: IF D<180 THEN D=180\n"
"320 GOSUB 450: GOSUB 500: GOTO 100\n"
"350 V=V-1: TONEW 150,300: GOSUB 450: IF V=0 THEN 600\n"
"360 GOSUB 500: GOTO 100\n"
"400 LOCATE R,Q: PRINT LEFT$(B$,P);MID$(W$,P+1);: RETURN\n"
"450 LOCATE 0,0: PRINT \"WORD RAIN  SCORE \";S;\"  LIVES \";V;\" \";: RETURN\n"
"500 K=RND(N): RESTORE: READ X: FOR I=0 TO K: READ W$: NEXT I\n"
"510 P=0: R=2: Q=RND(SCRW()+1-LEN(W$)): T=MILLIS(): GOSUB 400: RETURN\n"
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
"25 REM U BY O IS THE SCREEN, W THE WIDTH OF A BRICK; THE BAT IS 12 PIXELS UP FROM THE BOTTOM\n"
"30 DIM K(40): RSEED MILLIS(): S=0: L=3: F=20: U=PIXW(): O=PIXH(): W=U/8\n"
"40 CLS: N=40: Z=1: FOR I=0 TO 39: K(I)=1: GOSUB 500: NEXT I\n"
"50 B=U/2-14: BOX B,O-12,27,3: GOSUB 600\n"
"60 X=B+13: Y=120: H=RND(3)-1: V=2: DELAY 800\n"
"100 T=MILLIS(): BOX X,Y,1,1,0: X=X+H: Y=Y+V\n"
"110 IF X<0 THEN X=0: H=ABS(H)\n"
"120 IF X>U-3 THEN X=U-3: H=-ABS(H)\n"
"130 IF Y<10 THEN Y=10: V=2\n"
"140 IF Y>=19 AND Y<60 THEN GOSUB 700: IF N=0 THEN 900\n"
"150 IF V>0 AND Y>=O-15 AND Y<=O-12 THEN IF X+1>=B AND X<=B+27 THEN V=-2: H=(X-B-13)/5: TONE 600,15\n"
"160 IF Y>O-3 THEN 800\n"
"170 BOX X,Y,1,1\n"
"180 K=INKEY(): IF K=29 OR K=97 THEN D=-12: GOSUB 650\n"
"190 IF K=28 OR K=100 THEN D=12: GOSUB 650\n"
"200 IF MILLIS()-T<F THEN 200\n"
"210 GOTO 100\n"
"500 C=I%8*W+2: E=I/8*8+20: FOR J=0 TO 5: LINE C,E+J,C+W-3,E+J,Z: NEXT J: RETURN\n"
"600 LOCATE 0,0: PRINT \"BRICK BASH  SCORE \";S;\"  BALLS \";L;\" \";: RETURN\n"
"650 BOX B,O-12,27,3,0: B=B+D: IF B<0 THEN B=0\n"
"660 IF B>U-28 THEN B=U-28\n"
"670 BOX B,O-12,27,3: RETURN\n"
"700 C=(X+1)/W: R=(Y-19)/8: IF R>4 OR C>7 THEN RETURN\n"
"710 I=R*8+C: IF K(I)=0 THEN RETURN\n"
"720 K(I)=0: Z=0: GOSUB 500: V=-V: S=S+(5-R)*10: N=N-1: TONE 1300-R*150,20\n"
"730 GOSUB 600: RETURN\n"
"800 L=L-1: GOSUB 600: TONEW 200,150: TONEW 120,300: IF L=0 THEN 950\n"
"810 GOTO 60\n"
"900 BOX X,Y,1,1,0: FOR I=0 TO 4: TONEW 523+I*131,80: NEXT I\n"
"910 IF F>8 THEN F=F-4\n"
"920 BOX B,O-12,27,3,0: GOTO 40\n"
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
"55 REM THE FIELD IS C+1 BY R+1 CELLS OF 8 PIXELS, UNDER THE LINE AT THE TOP\n"
"60 CLS: S=0: H=4: T=0: G=0: D=1: N=1: P=180: C=PIXW()/8-1: R=(PIXH()-16)/8-1: LINE 0,15,PIXW()-1,15\n"
"70 FOR I=0 TO 4: X(I)=8+I: Y(I)=12: SPRITE 1,X(I)*8,16+Y(I)*8: NEXT I\n"
"80 GOSUB 500: GOSUB 600\n"
"100 W=MILLIS(): IF (N+2)%4<>D THEN D=N\n"
"110 U=X(H): V=Y(H): IF D=0 THEN V=V-1\n"
"120 IF D=1 THEN U=U+1\n"
"130 IF D=2 THEN V=V+1\n"
"140 IF D=3 THEN U=U-1\n"
"150 IF U<0 OR U>C OR V<0 OR V>R THEN 800\n"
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
"500 A=RND(C+1): B=RND(R+1): IF POINT(A*8+4,B*8+20) THEN 500\n"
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
"30 DIM G(256): RSEED MILLIS(): SDEF 1,0,0,$18,$3C,$7E,$FF,$FF,$7E\n"
"40 Q=1: E=0: F=0: O=PIXW(): T=PIXH()\n"
"45 REM O BY T IS THE SCREEN: THE GROUND IS 224-T PIXELS HIGHER ON A SHORTER ONE\n"
"100 CLS: H=600: S=0\n"
"110 FOR X=0 TO O-1: S=S+RND(5)-2: IF S>6 THEN S=6\n"
"120 IF S<-6 THEN S=-6\n"
"130 H=H+S: IF H<420 THEN H=420: S=2\n"
"140 IF H>800 THEN H=800: S=-2\n"
"150 G(X)=H/4-(224-T): NEXT X\n"
"160 FOR X=10 TO 30: G(X)=G(20): NEXT X: FOR X=O-32 TO O-12: G(X)=G(O-22): NEXT X\n"
"170 FOR X=0 TO O-1: LINE X,G(X),X,T-1: NEXT X\n"
"180 J=20: K=G(20)-8: L=O-22: M=G(L)-8: SPRITE 1,J-4,K: SPRITE 1,L-4,M\n"
"190 W=RND(7)-3\n"
"200 LOCATE 0,0: PRINT \"PLAYER \";Q;\"  WINS \";E;\"-\";F;\"  WIND \";\n"
"210 IF W<0 THEN PRINT LEFT$(\"<<<\",-W);\"   \";\n"
"220 IF W>0 THEN PRINT LEFT$(\">>>\",W);\"   \";\n"
"230 IF W=0 THEN PRINT \"NONE\";\n"
"240 LOCATE 1,0: PRINT \"                                \": LOCATE 1,0\n"
"250 INPUT \"ANGLE (0-90)\"; A: IF A<0 OR A>90 THEN 240\n"
"260 LOCATE 2,0: PRINT \"                                \": LOCATE 2,0\n"
"270 INPUT \"POWER (1-100)\"; P: IF P<1 OR P>100 THEN 260\n"
"280 U=P*COS(A)/100*14/10: V=-(P*SIN(A)/100*14/10): R=-1\n"
"290 IF Q=1 THEN X=J*16: Y=(K-1)*16 ELSE X=L*16: Y=(M-1)*16: U=-U\n"
"300 GOSUB 420: X=X+U: Y=Y+V: V=V+4: U=U+W: C=X/16: D=Y/16\n"
"310 IF C<0 OR C>O-1 OR D>T-1 THEN 500\n"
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

static uint8_t g_cur_x = 0, g_cur_y = 0;   // the console's cursor: column and row (display.ino)
static bool g_keyboard_found = false;   // set by setup() when the keyboard answers

// ---- Persistent user settings ----
// Stored in the top SETTINGS_SIZE bytes of internal EEPROM (always internal,
// regardless of whether programs use the external SPI EEPROM).
// FORMAT stops before SETTINGS_ADDR so these survive a program format.
struct settings_t {
    uint8_t font;    // 0..3: font4x6, font6x8, font8x8, 8x8ext
    uint8_t blink;   // 0..3: 250ms, 500ms, 1000ms, off
    uint8_t cursor;  // 0..2: underscore, block, bar
    uint8_t flags;   // bit0=autorun on boot, bit1=beep on boot, bit2=logo screen on boot, bit3=colour screen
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
  // without ENABLE_TONES these are silent, so programs with sound still run
  'T','O','N','E','W'+0x80,
  'T','O','N','E'+0x80,
  'N','O','T','O','N','E'+0x80,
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
  'I','N','K'+0x80,
  'P','A','P','E','R'+0x80,
  'B','O','R','D','E','R'+0x80,
  'T','I','M','E'+0x80,
  'D','A','T','E'+0x80,
  'S','O','U','N','D'+0x80,
  'P','L','A','Y'+0x80,
  'E','N','V','E','L','O','P','E'+0x80,
  'Q','U','I','E','T'+0x80,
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
  KW_TONEW, KW_TONE, KW_NOTONE,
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
  KW_INK, KW_PAPER, KW_BORDER,
  KW_TIME, KW_DATE,
  KW_SOUND, KW_PLAY, KW_ENVELOPE, KW_QUIET,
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
  'H','O','U','R'+0x80,
  'M','I','N','U','T','E'+0x80,
  'S','E','C','O','N','D'+0x80,
  'D','A','Y'+0x80,
  'M','O','N','T','H'+0x80,
  'Y','E','A','R'+0x80,
  'P','I','X','W'+0x80,
  'P','I','X','H'+0x80,
  'P','L','A','Y','I','N','G'+0x80,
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
#define FUNC_HOUR    18   // HOUR() to YEAR() are in this order: clock_value() counts on it
#define FUNC_MINUTE  19
#define FUNC_SECOND  20
#define FUNC_DAY     21
#define FUNC_MONTH   22
#define FUNC_YEAR    23
#define FUNC_PIXW    24
#define FUNC_PIXH    25
#define FUNC_PLAYING 26
#ifdef ENABLE_EEPROM
#define FUNC_ESLOT   27
#define FUNC_ESIZE   28
#define FUNC_ELEN    29
#define FUNC_UNKNOWN 30
#else
#define FUNC_UNKNOWN 27
#endif

// Functions that return a string
static const unsigned char strfunc_tab[] PROGMEM = {
  'L','E','F','T','$'+0x80,
  'R','I','G','H','T','$'+0x80,
  'M','I','D','$'+0x80,
  'C','H','R','$'+0x80,
  'S','T','R','$'+0x80,
  'T','I','M','E','$'+0x80,
  'D','A','T','E','$'+0x80,
  0
};
#define STRFUNC_LEFT    0
#define STRFUNC_RIGHT   1
#define STRFUNC_MID     2
#define STRFUNC_CHR     3
#define STRFUNC_STR     4
#define STRFUNC_TIME    5
#define STRFUNC_DATE    6
#define STRFUNC_UNKNOWN 7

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
static void boot_splash_card(void);
static void splash_wait(uint8_t col, uint8_t row);
static bool col_fitted(void);
static uint8_t col_byte(uint8_t b);
static void col_word(int v);
static bool col_read(int x, int y);
static bool disp_card(void);
static bool disp_lost(void);
static uint16_t basic_free(void);
static uint16_t mem_size(void);
static uint8_t tv_takeover(uint8_t len);
static uint8_t disp_cols(void);
static uint8_t disp_rows(void);
static int disp_w(void);
static int disp_h(void);
static void disp_at(uint8_t col, uint8_t row);
static void disp_scroll(void);
static void disp_clear(void);
static void disp_flip(uint8_t shape);
static void con_putc(uint8_t c);
static uint8_t disp_tcols(void);
static void disp_put(uint8_t col, uint8_t row, unsigned char c);
static void disp_block(uint8_t col, uint8_t row, uint8_t w, bool invert);
static void disp_blank(uint8_t col, uint8_t row);
static uint8_t disp_text(uint8_t col, uint8_t row, const char *p);
static uint8_t disp_num(uint8_t col, uint8_t row, long n);
static uint8_t disp_page(const char *p);
static void disp_shift(bool up);
static uint8_t settings_row(uint8_t row, bool sel, const char *label, const char *val);
static void col_ink(uint8_t c);
static void scr_pixel(int x, int y, char c);
static void scr_line(long x0, long y0, long x1, long y1, char c);
static void scr_circle(int x, int y, int r, char c);
static void scr_sprite(const unsigned char *d, int x, int y, char c);
static bool scr_point(int x, int y);
static bool rtc_read(uint8_t *t);
static bool clock_stmt(bool date);
static void clock_str(unsigned char *dest, bool date);
static short int clock_value(uint8_t which);
static bool disp_start(void);
static void tv_start(void);
static bool key_held(void);
static uint8_t snd_xfer(uint8_t b);
static void snd_find(void);
static bool snd_answers(uint8_t tries);
static uint16_t snd_crc(void);
static void snd_hold_reset(bool hold);
static uint8_t isp(uint8_t a, uint8_t b, uint8_t c, uint8_t d);
static bool isp_wait(void);
static bool isp_enter(void);
static bool snd_program(void);
static bool snd_byte(uint8_t b);
static bool snd_word(uint16_t v);
static void snd_stop(void);
static bool snd_note(uint8_t cmd, uint8_t v, uint16_t f, uint16_t ms, uint8_t vol);
static uint8_t snd_status(void);
static short int snd_playing(short int v);
static bool sound_stmt(uint8_t kw, bool *brk);
static bool snd_tone(uint16_t freq, uint16_t ms);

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
  ERR_NOCOLOUR,
  ERR_NOCLOCK,
  ERR_NOSOUND,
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
  "NO MEMORY CARD\0"
  "NO COLOUR CARD\0"
  "NO CLOCK\0"
  "NO SOUND CHIP\0";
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

  program_start = program + (disp_card() ? 0 : TV_FB_SIZE);   // on the TV, its picture is below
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
  if(disp_lost()) { tv_takeover(0); goto ready; }   // the colour card stopped answering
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

  if(!getln( 0, program_end+sizeof(LINENUM), false, edit_len )) {   // no prompt character: READY. is the prompt
    // the colour card stopped answering: the TV takes over, with the line being typed
    uint8_t n = 0;
    while(program_end[sizeof(LINENUM) + n] != NL) n++;
    edit_len = tv_takeover(n);
    goto ready;
  }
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
  snd_stop();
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
  snd_stop();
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
    // Warm restart, like SYS 64738 on a C64: clear the screen, show the banner. The display
    // stays the one chosen at power-on.
    disp_clear();
    print_welcome_setup();
    return;

  case KW_AWRITE:  // AWRITE <pin>, HIGH|LOW
    isDigital = false;
    goto awrite;
  case KW_DWRITE:  // DWRITE <pin>, HIGH|LOW
    isDigital = true;
    goto dwrite;

  case KW_INK:
  case KW_PAPER:
  case KW_BORDER:
    goto colour_stmt;
  case KW_TIME:
  case KW_DATE:
    // TIME h,m[,s] / DATE d,m,y: set the clock chip (clock.ino)
    if(!clock_stmt(table_index == KW_DATE)) goto qwhat;   // its own error, if it gave one, comes first
    goto run_next_statement;
  case KW_SOUND:
  case KW_PLAY:
  case KW_ENVELOPE:
  case KW_QUIET:
    // the sound chip (sound.ino); SOUND uses the speaker without it
    {
      bool brk;
      if(!sound_stmt(table_index, &brk)) goto qwhat;   // its own error, if it gave one, comes first
      if(brk) goto do_break;
    }
    goto run_next_statement;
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

      scr_sprite(sdata, x, y, (char)c);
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

  case KW_TONEW:
  case KW_TONE:
    alsoWait = (table_index == KW_TONEW);
    goto tonegen;
  case KW_NOTONE:
    goto tonestop;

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

      // A cell for each of its pixels (solid when set), on rows 2-9 from column 2, and
      // the sprite itself, full size, to the right.
      disp_clear();
      disp_num(disp_text(0, 0, PSTR("SPRITE EDITOR - ID:")), 0, id);
      disp_text(0, disp_rows() - 2, PSTR("WASD:MOVE  SPC:TOGGLE"));
      disp_text(0, disp_rows() - 1, PSTR("C:CLEAR I:INVERT ENTER:END"));
      uint8_t cw = disp_card() ? 8 : FONT_W, ch = disp_card() ? 8 : FONT_H;   // a cell, in pixels

      uint8_t cx = 0, cy = 0, was_x = 0, was_y = 0;
      bool editing = true, all = true;
      while(editing) {
        // The cells that changed: all of them, or the ones under the old and new cursor
        for(uint8_t r = 0; r < 8; r++)
          for(uint8_t c = 0; c < 8; c++) {
            if(!all && !(r == cy && c == cx) && !(r == was_y && c == was_x)) continue;
            bool set = sdata[r] & (0x80 >> c);
            disp_put(2 + c, 2 + r, (r == cy && c == cx) ? '+' : set ? ' ' : '.');
            if(set) disp_block(2 + c, 2 + r, 1, true);
          }
        for(uint8_t r = 2; r < 4; r++) disp_block(12, r, 3, false);   // room for the sprite, 16 pixels or more
        scr_sprite(sdata, 12 * cw + 4, 2 * ch + 4, 1);
        was_x = cx; was_y = cy; all = false;

        while(!keyboard.available());
        int k = kb_read();

        if(k == 'w' || k == 'W') { if(cy > 0) cy--; }
        else if(k == 's' || k == 'S') { if(cy < 7) cy++; }
        else if(k == 'a' || k == 'A') { if(cx > 0) cx--; }
        else if(k == 'd' || k == 'D') { if(cx < 7) cx++; }
        else if(k == ' ') { sdata[cy] ^= (0x80 >> cx); }
        else if(k == 'c' || k == 'C') { for(int i=0; i<8; i++) sdata[i] = 0; all = true; }
        else if(k == 'i' || k == 'I') { for(int i=0; i<8; i++) sdata[i] = ~sdata[i]; all = true; }
        else if(k == CR || k == NL || k == KEY_ESC) { editing = false; }
      }
      disp_clear();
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
    disp_clear();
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
    unsigned short address;   // offset from the program's start, same as PEEK and DUMP

    // Work out where to put it
    expression_error = 0;
    value = expression();
    if(expression_error)
      goto qwhat;
    address = (unsigned short)value;
    if(address >= mem_size()) FAIL(ERR_VALUE);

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
    program_start[address] = (unsigned char)value;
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
    // Uses same addressing as PEEK: offset 0 = the program's first byte.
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

    if(addr >= mem_size()) goto run_next_statement;
    if(addr + count > mem_size()) count = mem_size() - addr;

    line_terminator();
    for(unsigned int i = 0; i < count; i++) {
      if(i % 8 == 0) {
        if(i > 0) line_terminator();
        if(breakcheck()) goto do_break;
        printHex4(addr + i);
        outchar(':');
      }
      outchar(' ');
      printHex2(program_start[addr + i]);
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

tonestop:
  if(GPIOR0 & SND_FITTED) { if(!snd_tone(0, 0)) goto do_break; goto run_next_statement; }
#ifdef ENABLE_TONES
  TV.noTone();
#endif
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

    if(GPIOR0 & SND_FITTED) {   // the sound chip's voice 0 (sound.ino)
      if(!snd_tone(freq > 0 && duration > 0 ? freq : 0, duration > 0 ? duration : 0)) goto do_break;
      if(alsoWait && duration > 0 && wait_ms(duration)) goto do_break;
      goto run_next_statement;
    }
#ifdef ENABLE_TONES
    if( freq <= 0 || duration <= 0 )
      TV.noTone();            // TONEW 0,ms is a rest
    else
      snd_on( freq, duration );
#endif
    if( alsoWait && duration > 0 ) {   // without a buzzer TONEW still takes its time
      if( wait_ms( duration )) goto do_break;
#ifdef ENABLE_TONES
      TV.noTone();
#endif
    }
    goto run_next_statement;
  }

cls:
  disp_clear();
  goto run_next_statement;

colour_stmt:
  {
    // INK, PAPER and BORDER set the colour card's colours, 0-15, when it is the display
    uint8_t kw = table_index;
    expression_error = 0;
    short int v = expression();
    if(expression_error || !at_eol()) goto qwhat;
    if(v < 0 || v > 15) FAIL(ERR_VALUE);
    if(!disp_card()) FAIL(ERR_NOCOLOUR);
    col_byte(kw == KW_INK ? 0x10 : kw == KW_PAPER ? 0x11 : 0x12); col_byte(v);
    if(!disp_card()) FAIL(ERR_NOCOLOUR);   // it stopped answering: the console is on the TV now
  }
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
    // Keep the cursor on the screen: TVout doesn't check, and would write past the framebuffer
    disp_at(constrain(col, 0, disp_cols() - 1), constrain(row, 0, disp_rows() - 1));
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
    scr_pixel(x, y, (char)c);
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
    scr_line(x0, y0, x1, y1, (char)c);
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
    scr_line(x,  y,  x1, y,  (char)c);
    scr_line(x,  y,  x,  y1, (char)c);
    scr_line(x1, y,  x1, y1, (char)c);
    scr_line(x,  y1, x1, y1, (char)c);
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
    scr_circle(x, y, r, (char)c);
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

    int sw = disp_w(), sh = disp_h();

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
        scr_pixel(px, (int)py, 1);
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
      "SCRW() SCRH()  size in chars\n"
      "PIXW() PIXH()  size in pixels\n"
      "ABS(n) RND(n) SQR(n) RSEED n\n"
      "SIN(d) COS(d)  deg, -100..100\n"
      "PEEK(a) POKE a,v  DUMP a,n\n"
      "DATA v[,v...]  READ v[,v...]\n"
      "RESTORE  reset DATA pointer";
    static const char hp4[] PROGMEM =
      "== DISPLAY & CLOCK ========\n"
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
      "INK c PAPER c BORDER c 0-15\n"
      "  (on the colour card)\n"
      "\n"
      "TIME h,m[,s]  DATE d,m,y\n"
      "TIME$ DATE$ HOUR() MINUTE()\n"
      "SECOND() DAY() MONTH() YEAR()";
    static const char hp_snd[] PROGMEM =
      "== SOUND ==================\n"
      "TONE f,ms    start tone\n"
      "TONEW f,ms   play & wait\n"
      "NOTONE       stop tone\n"
      "\n"
      "Sound chip: 4 voices, v 0-3\n"
      "SOUND v,f,ms[,vol]  queue a\n"
      "  note: f 0 rest, vol 0-15\n"
      "PLAY v,A$  a tune in A$:\n"
      "  C-B, then # + - len .\n"
      "  R rest  O n octave  < >\n"
      "  L n length (4 quarter)\n"
      "  T n tempo  V n volume\n"
      "  PLAY 0,\"T120 L8 CDEG>C4\"\n"
      "ENVELOPE v,wave,a,d,s,r\n"
      "  wave 0 square 1 triangle\n"
      "  2 sawtooth 3 noise\n"
      "  a d r ms, s level 0-15\n"
      "QUIET        stop them all\n"
      "PLAYING(v)   1 while v plays\n"
      "TONE plays on voice 0.";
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
      "ECHAIN [n]      load+run slot n\n"
      "ELIST           slot directory\n"
      "ELIST n         list slot n\n"
      "Pin9: H=ext(8KB) L=int(4KB)";
    static const char * const help_pages[] PROGMEM = {
      hp0, hp1, hp2, hp3, hp4, hp_snd, hp5
    };
    const uint8_t N_PAGES = 7;

    uint8_t pg = 0;

    while (true) {   // each page fits 32 x 22, the colour card's screen less the footer
      disp_clear();
      disp_page((const char *)pgm_read_word(&help_pages[pg]));

      uint8_t fy = disp_rows() - 2;
      disp_text(0, fy, PSTR("SPC/S:NEXT  W:PREV  ESC:EXIT"));
      uint8_t c = disp_text(0, fy + 1, PSTR("PAGE "));
      c = disp_num(c, fy + 1, pg + 1);
      c = disp_text(c, fy + 1, PSTR(" OF "));
      disp_num(c, fy + 1, N_PAGES);

      while (!keyboard.available());
      int k = kb_read();

      if      (k == ' ' || k == CR || k == 's' || k == 'S' || k == NL)
        pg = (pg + 1 >= N_PAGES) ? 0 : pg + 1;
      else if (k == 'w' || k == 'W' || k == 'b' || k == 'B' || k == KEY_UP)
        pg = (pg == 0) ? N_PAGES - 1 : pg - 1;
      else if (k == KEY_ESC) {
        disp_clear();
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

    static const char sm_rule[] PROGMEM = "------------------------------";
    disp_clear();

    settings_t tmp = g_settings;
    uint8_t sel = 0;  // 0=Font 1=Blink 2=Cursor 3=Autorun 4=Beep 5=Logo 6=H-start 7=V-start

    while (true) {
      disp_text(0, 0, PSTR("    SETTINGS"));
      disp_text(0, 1, sm_rule);
      settings_row(2, sel == 0, PSTR("FONT:    "), (const char *)pgm_read_word(&sm_fonts[tmp.font]));
      settings_row(3, sel == 1, PSTR("BLINK:   "), (const char *)pgm_read_word(&sm_blinks[tmp.blink]));
      settings_row(4, sel == 2, PSTR("CURSOR:  "), (const char *)pgm_read_word(&sm_cursors[tmp.cursor]));
      settings_row(5, sel == 3, PSTR("AUTORUN: "), (tmp.flags & SETTINGS_FLAG_AUTORUN)   ? PSTR("ON ") : PSTR("OFF"));
      settings_row(6, sel == 4, PSTR("BEEP:    "), (tmp.flags & SETTINGS_FLAG_BOOT_BEEP) ? PSTR("ON ") : PSTR("OFF"));
      settings_row(7, sel == 5, PSTR("LOGO:    "), (tmp.flags & SETTINGS_FLAG_LOGO)      ? PSTR("ON ") : PSTR("OFF"));
      disp_text(disp_num(settings_row(8, sel == 6, PSTR("H-START: "), PSTR("")), 8, tmp.h_start), 8, PSTR("  "));
      disp_text(disp_num(settings_row(9, sel == 7, PSTR("V-START: "), PSTR("")), 9, tmp.v_start), 9, PSTR("  "));
      disp_text(0, 10, sm_rule);
      disp_text(0, 11, PSTR("W/S:MOVE  SPC:CHANGE"));
      disp_text(0, 12, PSTR("A/D:NUDGE  ESC:SAVE&EXIT"));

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
        disp_clear();
        goto warmstart;
      }
    }
  }

demos_menu:
  {
    disp_clear();
    disp_text(0, 0, PSTR("  BUILT-IN DEMOS"));
    disp_text(0, 1, PSTR("W/S:MOVE  ENTER:RUN  ESC:EXIT"));
    disp_text(0, 2, PSTR("------------------------------"));

    // As many as fit under the heading (all of them on the TV); the list scrolls. Only
    // what changes is drawn again: the marker, or the whole list when it scrolls.
    uint8_t demos_sel = 0, demos_top = 0, drawn_top = 0xFF, drawn_sel = 0;
    while(true) {
      uint8_t shown = disp_rows() - 3;
      if(demos_sel < demos_top) demos_top = demos_sel;
      if(demos_sel >= demos_top + shown) demos_top = demos_sel - shown + 1;
      if(demos_top != drawn_top) {
        for(uint8_t i = 0; i < shown; i++) {
          uint8_t di = demos_top + i, c = 0;
          if(di < NUM_DEMOS) {
            c = disp_text(0, i + 3, di == demos_sel ? PSTR("> ") : PSTR("  "));
            c = disp_text(c, i + 3, (const char *)pgm_read_word(&demo_names[di]));
          }
          disp_blank(c, i + 3);
        }
      } else if(demos_sel != drawn_sel) {
        disp_put(0, drawn_sel - demos_top + 3, ' ');
        disp_put(0, demos_sel - demos_top + 3, '>');
      }
      drawn_top = demos_top; drawn_sel = demos_sel;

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
        disp_clear();
        goto warmstart;
      }
    }
  }
}
