"""Run the test scripts on the emulated chip and compare with the PC test rig.

    python emulator/check.py            all cases
    python emulator/check.py WORDS      only cases whose name contains WORDS
    python emulator/check.py -v WORDS   also print both screens for differences

tests/run.py compiles the interpreter for the PC. This runs the same scripts
through the real firmware on the emulated ATmega1284p and compares the final
screens, so it also covers what the PC build can't: the real 16 KB of RAM and
the chip's stack, the AVR compiler, interrupts and timing. Build first with
python emulator/build.py.
"""
import glob, math, os, re, struct, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, 'tests'))
import cases, run

EMU = os.environ.get('AVREMU', os.path.join(HERE, 'build', 'avremu.exe'))   # AVREMU: use another build

# Cases whose screens are expected to differ, and why.
EXPECTED = {
    'the SD card is not emulated': ['SAVE LOAD', 'LOAD missing keeps prog', 'SAVE in program', 'error files'],
    'graphics cover the text (the PC rig draws no pixels)': ['sprite survives run', 'circle edge', 'plot', 'prog CIRCLES.BAS',
                                                             'prog CALC.BAS', 'prog GRAPH.BAS', 'prog ORBIT.BAS', 'prog SHEET.BAS'],
    'depends on timing or random numbers': ['prog INVADERS.BAS', 'prog LANDER.BAS', 'prog LANDER_S.BAS', 'prog MAZE.BAS',
                                            'prog ODE_TO_JOY.BAS', 'prog WORDPRO.BAS'],
    'the PC build has a different amount of memory': ['fill memory'],
    'the real chip runs out of stack first and says NESTED TOO DEEP': ['deep parens'],
}
WHY = {name: why for why, names in EXPECTED.items() for name in names}


def norm(s):
    s = re.sub(r'\d+ BYTES FREE', 'N BYTES FREE', s.replace('\r', ''))
    lines = [l.rstrip() for l in s.split('\n')]
    while lines and not lines[-1]:
        lines.pop()
    if lines:
        lines[-1] = lines[-1].rstrip('?_').rstrip()   # the cursor
    while lines and not lines[-1]:
        lines.pop()
    return lines


def compare(case):
    name, script, must, no, env = case
    env = env or {}
    if '@sd' in script or set(env) - {'RTC'} or (not cases.FILEIO and cases.needs_sd(case)):
        return name, 'skip', [], []
    opts = ['--rtc', env['RTC']] if 'RTC' in env else []   # the clock chip, from the same time
    h = subprocess.run([run.EXE], input=script.encode(), capture_output=True, timeout=30,
                       env=dict(os.environ, SCREEN='1', **env)).stdout.decode('latin1').replace('\r', '')
    h = h.split('<SCREEN>\n', 1)[-1].split('\n<T=', 1)[0]
    try:
        e = subprocess.run([EMU, '--headless'] + opts, input=script.encode(), capture_output=True,
                           timeout=180).stdout.decode('latin1')
    except subprocess.TimeoutExpired:
        e = '<emulator did not finish>'
    hn, en = norm(h), norm(e)
    # The demos draw over their text and depend on timing, so their screens can't
    # match the PC rig's: on the chip they only have to run without an error
    if name.startswith('demo '):
        bad = [n for n in no if n in e or (n == '<TIMEOUT>' and e == '<emulator did not finish>')]
        # the program's first line must be listed: on the chip's screen a long one wraps
        flat = ''.join(e.split())   # without spaces, as a wrap at a space loses the space
        bad += [m for m in must if ''.join(m.split()) not in flat]
        return name, 'different' if bad else 'same', hn, en
    return name, 'same' if hn == en else 'different', hn, en


# The memory card, which only the emulator has: name, options, script, must show, must not show.
# --jumper is MEM_SELECT held high with the card out, as when it is pulled from the board.
_long = ''.join(f'{i * 10} PRINT "LINE {i} OF A PROGRAM THAT TAKES A WHILE TO SAVE"\n' for i in range(1, 41))
CARD_CASES = [
    ('card save load', ['--card'], '10 PRINT "HI"\nESAVE\nNEW\nELOAD\nLIST\nMEM\n',
     ['LIST\n10 PRINT "HI"', '8192 EEPROM BYTES', '1/1 SLOTS USED'], ['NO MEMORY CARD']),
    ('card missing', ['--jumper'], '10 PRINT "HI"\nMEM\nESAVE\nELOAD\nELIST\nPRINT ESLOT(0)\nEWRITE 0,A\nLIST\n',
     ['MEM\n6789 BYTES FREE\nNO MEMORY CARD', 'ESAVE\nNO MEMORY CARD', 'ELOAD\nNO MEMORY CARD', 'ELIST\nNO MEMORY CARD',
      'ESLOT(0)\nNO MEMORY CARD', 'EWRITE 0,A\nNO MEMORY CARD', 'LIST\n10 PRINT "HI"'], ['EEPROM BYTES', '<TIMEOUT>']),
    ('card pulled while saving', ['--card', '--jumper'], _long + 'ESAVE\n@card out 300\nPRINT 123\n',
     ['ESAVE\nNO MEMORY CARD', 'PRINT 123\n123'], ['<TIMEOUT>']),
    ('card put back', ['--card', '--jumper'], '10 PRINT "HI"\n@card out\nESAVE\n@card in\nESAVE\nNEW\nELOAD\nLIST\n',
     ['ESAVE\nNO MEMORY CARD', 'LIST\n10 PRINT "HI"'], ['<TIMEOUT>']),
]


# The colour video card on the system bus, which only the emulator has: name, script, what
# the main screen must show, and pixels of the card's picture: (x, y) on the card's
# 256 x 192 screen (y -1: the border above it) and the colour, 0-15, it must have there.
CGA = [(0, 0, 0), (0, 0, 170), (0, 170, 0), (0, 170, 170), (170, 0, 0), (170, 0, 170), (170, 170, 0), (170, 170, 170),
       (85, 85, 85), (85, 85, 255), (85, 255, 85), (85, 255, 255), (255, 85, 85), (255, 85, 255), (255, 255, 85), (255, 255, 255)]
COLOUR_CASES = [
    ('colour paper and border', 'BORDER 4\nPAPER 2\nINK 14\nCLS\nPRINT "HI"\nPRINT SCRW;SCRH\n',
     ['<COLOUR SCREEN>\nREADY.\nPRINT "HI"\nHI\nREADY.\nPRINT SCRW;SCRH\n3224\nREADY.'], [((128, 100), 2), ((128, -1), 4), ((0, 0), 2)]),
    ('colour line and ink', 'PAPER 0\nCLS\nINK 12\nLINE 0,100,255,100\nINK 11\nPIXEL 40,150\n',
     [], [((0, 100), 12), ((200, 100), 12), ((255, 100), 12), ((128, 99), 0), ((40, 150), 11), ((41, 150), 0)]),
    ('colour print in a program', '10 PAPER 1:INK 15:CLS\n20 LOCATE 10,3\n30 PRINT "OK"\n50 PRINT "DONE"\nRUN\n',
     ['<COLOUR SCREEN>' + '\n' * 11 + '   OK\nDONE\nREADY.'], [((24, 80), 1), ((25, 81), 15)]),
    ('colour demo', open(os.path.join(os.path.dirname(EMU), '..', '..', 'programs', 'RAINBOW.BAS')).read() + 'RUN\n',
     ['16 COLOURS, TWO IN EVERY CELL', 'THE MAIN COMPUTER DREW THIS'], [((8, 16), 0), ((128, -1), 1)], 30),   # it waits for a key
    # The card's switch at TV (15 kHz RGB) instead of VGA, and flicked over while it runs:
    # the card changes over within a few frames, keeping what is on its screen
    ('colour at tv', 'BORDER 4\nPAPER 2\nINK 14\nCLS\nPRINT "HI"\nLINE 0,100,255,100\n',
     ['<COLOUR SCREEN>\nREADY.\nPRINT "HI"\nHI\nREADY.'], [((128, 50), 2), ((128, -1), 4), ((0, 100), 14), ((255, 100), 14), ((9, 8), 14)], None, ['--card-tv']),
    ('colour switch to tv', 'BORDER 4\nPAPER 2\nINK 14\nCLS\nLINE 0,100,255,100\n@card tv\n@wait 300\nPRINT "ON THE TV"\n',
     ['<COLOUR SCREEN>\nREADY.\nLINE 0,100,255,100\nREADY.\nPRINT "ON THE TV"\nON THE TV\nREADY.'], [((128, 50), 2), ((128, -1), 4), ((0, 100), 14), ((255, 100), 14)]),
    ('colour switch to vga', 'BORDER 4\nPAPER 2\nINK 14\nCLS\nLINE 0,100,255,100\n@card vga\n@wait 300\nPRINT "ON VGA"\n',
     ['<COLOUR SCREEN>\nREADY.\nLINE 0,100,255,100\nREADY.\nPRINT "ON VGA"\nON VGA\nREADY.'], [((128, 50), 2), ((128, -1), 4), ((0, 100), 14), ((255, 100), 14)], None, ['--card-tv']),
    # With the card fitted it is the display from power-on: what is typed, LIST, errors and
    # READY. are on the card, and TVout is never started
    ('colour console', '10 PRINT "HELLO"\nLIST\nRUN\nPRINT 1/0\nPRINT "A LONG LINE THAT GOES PAST THE 32 COLUMNS"\n',
     ['<no screen>', '\nREADY.\n10 PRINT "HELLO"\nLIST\n10 PRINT "HELLO"\nREADY.\nRUN\nHELLO\nREADY.\n'
      'PRINT 1/0\nDIVISION BY ZERO\nREADY.\nPRINT "A LONG LINE THAT GOES PAS\nT THE 32 COLUMNS"\nA LONG LINE THAT GOES PAST THE 3\n2 COLUMNS\nREADY.'], []),
    ('colour line editor', '@key 10 PRINT "HELO"\n@left 3\n@key L\n@enter\n@key 20 REM ABCX\n@bs 1\n@enter\n'
     '@up\n@bs 3\n@key DEF\n@enter\nEDIT 10\n@key !\n@enter\nLIST\n',
     ['LIST\n10 PRINT "HELLO"!\n20 REM DEF\nREADY.'], []),
    ('colour scrolling', 'FOR I=1 TO 30:PRINT I:NEXT\n@wait 1500\n10 PRINT "A LINE OF TEXT TO MAKE IT WRAP OVER THE END OF THE ROW HERE"\nLIST\n',
     ['29\n30\nREADY.\n10 PRINT "A LINE OF TEXT TO MAKE\n IT WRAP OVER THE END OF THE ROW\n HERE"\nLIST\n10 PRINT "A LINE OF TEXT TO MAKE\n IT WRAP OVER THE END OF THE ROW\n HERE"\nREADY.'], []),
    ('colour from power-on', 'PRINT "HI"\nBYE\nPRINT "HO"\n',   # white on blue; BYE stays on the card
     ['<COLOUR SCREEN>\n ** AVR BASIC COMPUTER', 'READY.\nPRINT "HO"\nHO\nREADY.'], [((128, 180), 1), ((128, -1), 1), ((0, 0), 1)]),
    # POINT asks the card (READ) and waits for its answer; SPRITE is drawn by the card. The
    # lines are short: on the card each key can wait 12 ms for the picture, and the typist
    # types far faster than a person, so a long line would overflow the keyboard's buffer.
    ('colour point and sprite', 'PAPER 0:INK 15:CLS\nPIXEL 240,180\nSDEF 1,255,129,129,129,129,129,129,255\n'
     'SPRITE 1,200,150\nA=POINT(240,180):B=POINT(241,180)\nC=POINT(207,157):D=POINT(201,151)\n'
     'PRINT A;"/";B;"/";C;"/";D;"/";POINT(300,10)\nSPRITE 1,200,150,2\nPRINT POINT(207,157)\n',   # 22 rows: no scrolling
     ['\n1/0/1/0/0\nREADY.', 'PRINT POINT(207,157)\n0\nREADY.'],
     [((240, 180), 15), ((241, 180), 0), ((200, 150), 0), ((207, 157), 0)]),
    # The full-screen tools draw on the console's screen: here the card's 32 x 24
    ('colour help', 'HELP\n@key sss\n@wait 1000\n',
     ['<COLOUR SCREEN>\n== VARIABLES & I/O ========\n',
      'RESTORE  RESET DATA POINTER\nSPC/S:NEXT  W:PREV  ESC:EXIT\nPAGE 4 OF 7'], [], 15),
    ('colour help sound', 'HELP\n@key sssss\n@wait 1000\n',
     ['<COLOUR SCREEN>\n== SOUND ==================\n', '\n  PLAY 0,"T120 L8 CDEG>C4"\n',
      'PLAYING(V)   1 WHILE V PLAYS\nTONE PLAYS ON VOICE 0.\n\nSPC/S:NEXT  W:PREV  ESC:EXIT\nPAGE 6 OF 7'], [], 15),
    ('colour settings', 'SETTINGS\n@key ss\n@wait 500\n',
     ['<COLOUR SCREEN>\n    SETTINGS\n', '\n> CURSOR:  UNDER\n', '\nA/D:NUDGE  ESC:SAVE&EXIT'], [], 15),
    ('colour demos scroll', 'DEMOS\n@key ' + 's' * 23 + '\n@wait 2000\n',   # 21 rows of the 25
     ['<COLOUR SCREEN>\n  BUILT-IN DEMOS\nW/S:MOVE  ENTER:RUN  ESC:EXIT\n------------------------------\n  KALEIDOSCOPE\n',
      '\n> ARTILLERY\n'], [], 25),
    ('colour wordpro', 'WORDPRO\n@key The quick brown fox jumps over the lazy dog and runs off.\n@wait 1000\n',
     ['\nTHE QUICK BROWN FOX JUMPS OVER\nTHE LAZY DOG AND RUNS OFF.'], [], 20),
    ('colour wordpro out', 'WORDPRO\n@key AB\n@esc\n@key q\n@key y\n@wait 500\nPRINT "BACK"\n',
     ['<COLOUR SCREEN>\n', 'PRINT "BACK"\nBACK\nREADY.'], []),
    # Back up past the top: the card scrolls its screen down (0x0E) and WORDPRO draws one row
    ('colour wordpro scroll', 'WORDPRO\n' + ''.join('@key L%d\n@enter\n' % i for i in range(30)) + '@up\n' * 26 + '@wait 1500\n',
     ['<COLOUR SCREEN>\n' + '?' * 32 + '\n?4\n' + ''.join('L%d\n' % i for i in range(5, 26)) + 'ESC:MENU'], [], 40),
    ('colour sheet', 'SHEET\n@key 12\n@enter\n@key 30\n@enter\n@wait 1000\n',
     ['<COLOUR SCREEN>\nA3'], [], 20),
    ('colour sprite editor', 'SEDIT 1\n@key  d \n@wait 300\n@enter\nSPRITE 1,0,180\nPRINT POINT(0,180);POINT(1,180);POINT(2,180)\n',
     ['POINT(2,180)\n110\nREADY.'], [((0, 180), 15), ((2, 180), 1)]),
    ('colour logo at power-on', 'SETTINGS\nsssss \x1b\n@wait 300\n@reset\n@wait 10\n',   # LOGO on
     ['<COLOUR SCREEN>\n', '      AVR BASIC COMPUTER      ', '         ATMEGA 1284P         ', '      * PRESS ANY KEY *       '],
     [((100, 28), 11), ((100, 40), 15), ((100, 84), 15), ((100, 148), 11)], 9.4),   # in the middle of the prompt's 500 ms on
    # A key held down at power-on: the TV is the display, and the card says so
    ('colour key held at power-on', 'PRINT "ON THE TV"\nINK 3\nINK 99\n',
     ['6799 BYTES FREE', 'ON THE TV\nREADY.', 'INK 3\nNO COLOUR CARD', 'INK 99\nVALUE OUT OF RANGE', 'THE TV IS THE DISPLAY'], [], None, ['--hold-key']),
    # The card stops answering (pulled out): the TV takes over, and the line being typed comes too
    ('colour card lost', 'PRINT "ON THE CARD"\n@colour out\n@wait 1000\nPRINT "NOW THE TV"\nINK 3\n',
     ['COLOUR CARD LOST\nREADY.\nPRINT "NOW THE TV"\nNOW THE TV\nREADY.\nINK 3\nNO COLOUR CARD\nREADY.'], []),
    # With the card as the display BASIC has the TV's picture memory too. When the card is lost
    # the program moves up to make room for it: an array that would be in the way is cleared
    ('colour memory', 'MEM\n10 PRINT "KEPT"\nDIM A(3500)\nA(3500)=7\nPRINT A(3500)\n@colour out\n@wait 1000\nLIST\nMEM\nPRINT A(3500)\n',
     ['12624 BYTES FREE', 'COLOUR CARD LOST\nREADY.\nLIST\n10 PRINT "KEPT"\nREADY.\nMEM\n6787 BYTES FREE', 'PRINT A(3500)\nARRAY NOT DIMENSIONED'], []),
    # the typed line comes across with the program
    ('colour card lost mid-line', '10 PRINT "KEPT"\n@key PRINT "TYPED\n@colour out\n@wait 1000\n@key "\n@enter\nRUN\n',
     ['COLOUR CARD LOST\nREADY.\nPRINT "TYPED"\nTYPED\nREADY.\nRUN\nKEPT\nREADY.'], []),
]


# Every demo in DEMOS runs on the colour card for a while without an error, as on the TV
for _i, _name in enumerate(cases.DEMO_NAMES):
    _keys = ''.join(f'@key {"s" * min(5, _i - j)}\n@wait 300\n' for j in range(0, _i, 5))
    COLOUR_CASES.append(('colour demo ' + _name.lower(), 'DEMOS\n' + _keys + '@enter\n' + cases._answers.get(_name, '@wait 3000\n') + '@esc\nLIST 10,10\n',
                         ['\n' + '\n'.join(cases.DEMO_FIRST[_i][k:k + 32].rstrip() for k in range(0, len(cases.DEMO_FIRST[_i]), 32))],   # in 32 columns
                         [], None, [], cases._not_break + ['<OOB']))


# Every program in programs/ types in and runs on the colour card without an error, as cases.py
# checks on the TV. The card's typist is slower, so each gets the time its typing takes.
for _f in sorted(glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'programs', '*.BAS'))):
    _src = open(_f).read()
    if 'PAPER ' in _src or re.search(r'PLAY \d,', _src): continue   # RAINBOW and TRIO, for the cards, have tests of their own
    COLOUR_CASES.append(('colour prog ' + os.path.basename(_f),
                         _src.rstrip('\n') + '\nRUN\n' + ('@key x\n' if 'INKEY' in _src else '') + '@wait 2000\n@esc\n@esc\n@esc\nPRINT 4321\n',
                         ['\n4321'], [], len(_src) * 3 // 100 + 40, [],
                         [e for e in cases.ERRORS if not e.startswith('BREAK')] + ['<OOB']))


# The sound chip on the Rev 2 board (--sound), which only the emulator has: name, script, what
# the screen must show, and checks of what the speaker played, recorded as a WAV:
#   ('notes', [f, ...])        the notes in this order, each held for 100 ms or more (3% out at most)
#   ('starts', [f, ...], f2)   the notes start with these, and the last is f2
#   ('chord', t, [f, ...])     t seconds into the recording, these frequencies all sound at once
#   ('noise', t)               noise at t s: far more zero crossings than any note here has
#   ('loud', lo, hi)           sound for between lo and hi seconds in all
# A fifth field: the emulator options instead of --sound (without --sound: no chip).
SOUND_CASES = [
    # a new chip, blank: the main firmware programs it at power-on (sound_fw.h), then it plays
    ('sound blank chip programmed', 'PLAY 0,"T120 O4 L8 CEG"\n@wait 1000\n', ['READY.', '<SOUND CHIP PROGRAMMED: ', ' PAGES, FUSES E0 D9 FD>'],
     [('notes', [262, 330, 392])], ['--sound-blank']),
    # a chip with another build in it: the CRC differs, so the main firmware writes this one in
    ('sound old chip updated', 'PLAY 0,"T120 O4 L8 CEG"\n@wait 1000\n', ['READY.', '<SOUND CHIP PROGRAMMED: '],
     [('notes', [262, 330, 392])], ['--sound-old']),
    # an up-to-date chip is left alone
    ('sound chip up to date', 'PRINT 1\n', ['READY.'], [], ['--sound']),
    ('sound play scale', 'PLAY 0,"T120 O4 L8 CDEFGAB>C"\n@wait 2500\n', ['READY.'],
     [('notes', [262, 294, 330, 349, 392, 440, 494, 523]), ('loud', 1.8, 2.2)]),
    # notes queue on the card and play while the program goes on; PLAYING follows them
    ('sound in the background', '10 SOUND 0,440,500: SOUND 0,660,500\n20 PRINT "GO ON";PLAYING(0)\n'
     '30 WHILE PLAYING(0): WEND\n40 PRINT "DONE";PLAYING(0)\nRUN\n', ['RUN\nGO ON1\nDONE0\nREADY.'],
     [('notes', [440, 660]), ('loud', 0.9, 1.1)]),
    ('sound chord', 'SOUND 0,262,800: SOUND 1,330,800: SOUND 2,392,800\n@wait 1000\n', [],
     [('chord', 0.3, [262, 330, 392]), ('loud', 0.7, 1.0)]),
    ('sound envelope and noise', 'ENVELOPE 3,3,1,100,0,50\nSOUND 3,4000,400\n@wait 600\nENVELOPE 1,1,50,0,15,100\nSOUND 1,500,400\n@wait 700\n',
     [], [('noise', 0.03), ('notes', [500])]),
    # TONE and TONEW play on voice 0
    ('sound tone', 'TONEW 880,300: TONE 660,300\n@wait 600\n', [], [('notes', [880, 660]), ('loud', 0.6, 0.7)]),
    ('sound quiet', '10 PLAY 0,"T60 L1 CCCC"\n20 DELAY 500\n30 QUIET\n40 PRINT "Q";PLAYING(0)\nRUN\n@wait 1000\n',
     ['RUN\nQ0\nREADY.'], [('notes', [262]), ('loud', 0.4, 0.6)]),
    # more than a voice's queue holds: the card makes BASIC wait, and Esc stops both
    ('sound esc while waiting', '10 FOR I=1 TO 9\n20 PLAY 0,"T200 O5 L8 CDEFGFEDCDEFGFED"\n30 NEXT I\n40 PRINT "NOT HERE"\n'
     'RUN\n@wait 1500\n@esc\nPRINT "BACK";PLAYING(0)\nPLAY 0,"T120 O3 A"\n@wait 700\n',
     ['BREAK IN 20\nREADY.\nPRINT "BACK";PLAYING(0)\nBACK0\nREADY.'], [('starts', [523, 587, 659, 698, 784], 220), ('loud', 1.5, 2.3)]),
    ('sound errors', 'SOUND 4,440,100\nSOUND 0,9999,100\nENVELOPE 0,4,1,1,1,1\nENVELOPE 0,0,1,1,16,1\nPLAY 0\nPLAY 4,"C"\nPRINT PLAYING(5)\nQUIET 1\n',
     ['SOUND 4,440,100\nVALUE OUT OF RANGE', 'SOUND 0,9999,100\nVALUE OUT OF RANGE', 'ENVELOPE 0,4,1,1,1,1\nVALUE OUT OF RANGE',
      'ENVELOPE 0,0,1,1,16,1\nVALUE OUT OF RANGE', 'PLAY 0\nSYNTAX ERROR', 'PLAY 4,"C"\nVALUE OUT OF RANGE',
      'PRINT PLAYING(5)\nVALUE OUT OF RANGE', 'QUIET 1\nSYNTAX ERROR'], [('loud', 0, 0)]),
    # without the card: SOUND and TONE on the speaker, one note after another; PLAY can't
    # both cards, stacked: the colour card is the display, and the two share the bus
    ('sound with the colour card', 'PAPER 2:CLS\nPLAY 0,"T120 O4 L8 CEG"\nPRINT "BOTH"\n@wait 1000\n',
     ['<COLOUR SCREEN>', 'PRINT "BOTH"\nBOTH\nREADY.'], [('notes', [262, 330, 392])], ['--sound', '--colour']),
    # the chirp at power-on (BEEP on in SETTINGS), on the card: 880 Hz for 120 ms
    ('sound chirp', 'SETTINGS\nssss \x1b\n@wait 300\n@reset\n@wait 500\n', [], [('notes', [880]), ('loud', 0.1, 0.25)]),
    # the demo program, with both cards: four voices for 24 s; here the first 5
    ('sound prog TRIO.BAS', open(os.path.join(ROOT, 'programs', 'TRIO.BAS')).read() + 'RUN\n@wait 5000\n@esc\nPRINT 4321\n',
     [' OF 16\n', 'BREAK IN 170', '\n4321\nREADY.'], [('loud', 4.0, 5.5)], ['--sound', '--colour']),
    # (a statement that waits lets the typist type on, and the keyboard's queue holds 8 keys: so
    # a program, or a wait after it)
    ('sound without the card', '10 SOUND 0,440,300: SOUND 1,660,300\n20 ENVELOPE 0,1,1,1,1,1\nRUN\n@wait 800\nPLAY 0,"C"\nPRINT PLAYING(0)\n',
     ['PLAY 0,"C"\nNO SOUND CHIP', 'PRINT PLAYING(0)\n0\nREADY.'], [('notes', [440, 660])], []),
]


def wav_read(path):
    with open(path, 'rb') as f:
        b = f.read()
    rate = int.from_bytes(b[24:28], 'little')
    n = (len(b) - 44) // 2
    return rate, struct.unpack('<%dh' % n, b[44:44 + 2 * n])


def wav_windows(x, rate, ms=25):
    """(time, rms, frequency) for each window of ms milliseconds: the frequency from the
    first and last upward zero crossings in it, found to a fraction of a sample"""
    w = rate * ms // 1000
    out = []
    for i in range(0, len(x) - w, w):
        seg = x[i:i + w]
        m = sum(seg) / w
        rms = math.sqrt(sum((v - m) ** 2 for v in seg) / w)
        up = [k + (m - a) / (b - a) for k, (a, b) in enumerate(zip(seg, seg[1:])) if a < m <= b]
        f = (len(up) - 1) / ((up[-1] - up[0]) / rate) if len(up) > 2 and up[-1] > up[0] else 0
        out.append((i / rate, rms, f))
    return out


def goertzel(seg, rate, f):
    k = 2 * math.cos(2 * math.pi * f / rate)
    s1 = s2 = 0.0
    for v in seg:
        s1, s2 = v + k * s1 - s2, s1
    return math.sqrt(max(0.0, s1 * s1 + s2 * s2 - k * s1 * s2)) / len(seg)


def sound_check(case):
    name, script, must, checks = case[:4]
    opts = case[4] if len(case) > 4 else ['--sound']
    wav = os.path.join(os.path.dirname(EMU), f'sound-{abs(hash(name))}.wav')
    e = subprocess.run([EMU, '--headless'] + opts, input=script.encode(), capture_output=True, timeout=180,
                       env=dict(os.environ, EMU_WAV=wav)).stdout.decode('latin1').replace('\r', '')
    bad = [m for m in must if m not in e] + [n for n in ('<SOUND CHIP LOST', '<TIMEOUT>') if n in e]
    rate, x = wav_read(wav)
    os.remove(wav)
    win = wav_windows(x, rate)
    loud = [w for w in win if w[1] > 300]
    start = loud[0][0] if loud else 0          # the times of chords and noise are from the first sound
    for c in checks:
        if c[0] in ('notes', 'starts'):
            seq = []                            # runs of 4 or more windows (100 ms) near one pitch
            run_f, run_n = None, 0
            for t, rms, f in win + [(0, 0, 0)]:
                if rms > 300 and run_f and abs(f - run_f) < run_f * 0.03:
                    run_n += 1
                    continue
                if run_f and run_n >= 4 and (not seq or abs(seq[-1] - run_f) > run_f * 0.03):
                    seq.append(run_f)
                run_f, run_n = (f, 1) if rms > 300 and f > 20 else (None, 0)
            near = lambda a, b: abs(a - b) <= b * 0.03
            if c[0] == 'notes':
                ok = len(seq) == len(c[1]) and all(map(near, seq, c[1]))
            else:
                ok = len(seq) > len(c[1]) and all(map(near, seq, c[1])) and near(seq[-1], c[2])
            if not ok:
                bad.append(f'notes {[round(f) for f in seq]}, not {c[1]}')
        elif c[0] == 'chord':
            i = int((start + c[1]) * rate)
            seg = x[i:i + rate // 5]
            levels = {f: goertzel(seg, rate, f) for f in c[2]}
            off = [goertzel(seg, rate, f * 1.12) for f in c[2]]   # two semitones up, for comparison
            if min(levels.values()) < 4 * max(off):
                bad.append(f'chord at {c[1]} s: {[round(v) for v in levels.values()]} against {[round(v) for v in off]}')
        elif c[0] == 'noise':
            t0 = start + c[1]
            near = [w for w in win if t0 <= w[0] < t0 + 0.1 and w[1] > 300]
            if not near or min(w[2] for w in near) < 2000:
                bad.append(f'no noise at {c[1]} s: {[round(w[2]) for w in near]}')
        elif c[0] == 'loud':
            secs = len(loud) * 0.025
            if not c[1] - 0.05 <= secs <= c[2] + 0.05:
                bad.append(f'sound for {secs:.2f} s, not {c[1]}-{c[2]}')
    return name, bad, e


def colour_check(case):
    # A fifth field stops the run after that many emulated seconds, inside a full-screen
    # tool, which waits for keys: the run would otherwise go on until BASIC's prompt.
    name, script, must, pixels = case[:4]
    stop = case[4] if len(case) > 4 else None
    extra = case[5] if len(case) > 5 else []   # a sixth field: more emulator options
    never = case[6] if len(case) > 6 else []   # a seventh: text that must not appear
    shot = os.path.join(run.BUILD if hasattr(run, 'BUILD') else os.path.dirname(EMU), f'colour-{abs(hash(name))}.bmp')
    e = subprocess.run([EMU, '--headless', '--colour-shot', shot] + (['--timeout', str(stop)] if stop else []) + extra,
                       input=script.encode(), capture_output=True, timeout=180).stdout.decode('latin1').replace('\r', '')
    bad = [m for m in must if m not in e] + [n for n in ('<COLOUR CARD LOST', '<TIMEOUT>') if n in e and not (stop and n == '<TIMEOUT>')]
    bad += [n.strip() for n in never if n in e]
    if pixels:
        with open(shot, 'rb') as f:
            b = f.read()
        w, h = int.from_bytes(b[18:22], 'little'), int.from_bytes(b[22:26], 'little')
        stride = (w * 3 + 3) & ~3
        for (x, y), c in pixels:
            if w == 256:    # VGA: a pixel to a pixel, each line twice, from line 48 of the saved picture
                sx, sy = x, 48 + 2 * (y if y >= 0 else -20)
            else:           # TV: the picture's first pixel is at cycle 211 and its first line 66: 2 cycles
                # to a pixel of the saved picture, which starts at cycle 200 and line 24, each line twice
                sx, sy = (11 + 4 * x + 2) // 2, (66 - 24 + (y if y >= 0 else -20)) * 2
            o = 54 + (h - 1 - sy) * stride + sx * 3
            got = (b[o + 2], b[o + 1], b[o])
            if max(abs(g - v) for g, v in zip(got, CGA[c])) > 8:   # the DAC gives 0.25 V for 85 (0.23 V)
                bad.append(f'({x},{y}) is {got}, not colour {c}')
        os.remove(shot)
    return name, bad, e


def card_check(case):
    name, opts, script, must, no = case
    e = subprocess.run([EMU, '--headless'] + opts, input=script.encode(), capture_output=True,
                       timeout=180).stdout.decode('latin1').replace('\r', '')
    bad = [m for m in must if m not in e] + [n for n in no if n in e]
    return name, bad, e


def main():
    args = [a for a in sys.argv[1:] if a != '-v']
    verbose = '-v' in sys.argv
    if not os.path.exists(EMU):
        sys.exit('Build the emulator first: python emulator/build.py')
    run.build()
    todo = [c for c in cases.T if not args or args[0] in c[0]]
    card = [c for c in CARD_CASES if not args or args[0] in c[0]]
    colour = [c for c in COLOUR_CASES if not args or args[0] in c[0]]
    sound = [c for c in SOUND_CASES if not args or args[0] in c[0]]
    with ThreadPoolExecutor(min(6, os.cpu_count() or 2)) as p:
        res = list(p.map(compare, todo))
        card_res = list(p.map(card_check, card))
        colour_res = list(p.map(colour_check, colour))
        sound_res = list(p.map(sound_check, sound))
    card_bad = [r for r in card_res if r[1]]
    colour_bad = [r for r in colour_res if r[1]]
    sound_bad = [r for r in sound_res if r[1]]
    for name, bad, e in colour_bad + sound_bad:
        print(f'FAILED {name}: {bad}')
        if verbose:
            print(e)
    for name, bad, e in card_bad:
        print(f'FAILED {name}: missing or unwanted {bad}')
        if verbose:
            print(e)
    same = sum(r[1] == 'same' for r in res)
    expected = [r for r in res if r[1] == 'different' and r[0] in WHY]
    bad = [r for r in res if r[1] == 'different' and r[0] not in WHY]
    for name, _, h, e in bad:
        print(f'DIFFERENT {name}')
        for i in range(max(len(h), len(e))):
            a = h[i] if i < len(h) else ''
            b = e[i] if i < len(e) else ''
            if a != b or verbose:
                print(f'  PC rig:   {a}\n  emulator: {b}')
                if not verbose:
                    break
    print(f'{same} the same, {len(expected)} different as expected, {len(bad)} unexpected differences, '
          f'{sum(r[1] == "skip" for r in res)} skipped (SD card files or settings the emulator lacks)')
    if verbose:
        for name, _, h, e in expected:
            print(f'expected: {name} ({WHY[name]})')
    if card:
        print(f'memory card: {len(card) - len(card_bad)} of {len(card)} passed')
    if colour:
        print(f'colour card: {len(colour) - len(colour_bad)} of {len(colour)} passed')
    if sound:
        print(f'sound chip: {len(sound) - len(sound_bad)} of {len(sound)} passed')
    sys.exit(1 if bad or card_bad or colour_bad or sound_bad else 0)


if __name__ == '__main__':
    main()
