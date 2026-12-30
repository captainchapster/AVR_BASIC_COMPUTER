"""Test cases for run.py. See README.md for the format."""
import glob, os, re

T = []
# every error message, taken from the sketch
SKETCH = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'AVR_BASIC_COMPUTER.ino'), encoding='utf-8').read()
ERRORS = [m + x for m in re.findall(r'^  "(.+)\\0"', SKETCH, re.M) for x in ('\n', ' IN ', '. TRY')]
# Whether the sketch is built with the SD card. If not, run.py runs the SD tests
# on a second build of the PC rig that has it, so that code stays tested.
FILEIO = re.search(r'^#define ENABLE_FILEIO\b', SKETCH, re.M) is not None
SD_ONLY = {'SAVE LOAD', 'LOAD missing keeps prog', 'SAVE in program', 'error files'}


def needs_sd(case):
    return '@sd' in case[1] or case[0] in SD_ONLY


def t(name, script, must=(), no=(), env=None):
    as_list = lambda x: [x] if isinstance(x, str) else list(x)
    T.append((name, script, as_list(must), [n for n in as_list(no) if n], env))


R='\nRUN'
t('spaces around * then +','PRINT 2 * 3 + 1','\n7\n')
t('spaces a * b * c','PRINT 2 * 3 * 4','\n24\n')
t('leading zero','PRINT 007+1','\n8\n')
t('min int','PRINT -32767-1','\n-32768\n')
t('high line numbers','40000 PRINT 1\nLIST','\n40000 PRINT 1\n','-25536 ')
t('string IF THEN','10 A$="YES"\n20 IF A$="YES" THEN PRINT "OK1"\n30 IF A$="NO" THEN PRINT "BAD" ELSE PRINT "OK2"'+R,['\nOK1\n','\nOK2\n'],'\nBAD')
t('input string then colon','10 INPUT A$: PRINT "GOT ";A$'+R+'\nBOB','\nGOT BOB')
t('direct input','INPUT A: PRINT A*2\n12345678901\nINPUT B: PRINT B*2\n21','\n42\n')
t('esc at INPUT','10 INPUT A\n20 GOTO 10'+R+'\n5\n@esc\nPRINT 77','\n77\n')
t('delay then colon','10 DELAY 10: PRINT "AFTER"'+R,'\nAFTER\n')
t('delay breakable','10 DELAY 30000\n20 PRINT "NO"'+R+'\n@esc',(),'<HANG')
t('delay negative','DELAY -5\nPRINT 5','\n5\n','<HANG')
t('error leaves run state','10 PRINT 1/0\n20 PRINT "LEAK"'+R+'\nPRINT 9','\n9\n','\nLEAK')
t('bitwise and','PRINT 6 AND 3\nPRINT 4 OR 1',['\n2\n','\n5\n'])
t('logical still ok','IF 1=1 AND 2=2 THEN PRINT "T"\nIF 1=2 OR 2=3 THEN PRINT "F"','\nT\n','\nF\n')
t('return inside for','10 FOR J=1 TO 9\n20 GOSUB 100\n30 NEXT J\n40 PRINT "DONE";J\n50 END\n100 FOR I=1 TO 5\n110 IF I=2 THEN RETURN\n120 NEXT I'+R,'\nDONE10\n',ERRORS)
t('return inside while','10 GOSUB 100\n20 PRINT "BACK"\n30 END\n100 WHILE 1=1\n110 RETURN\n120 WEND'+R,'\nBACK\n')
t('goto out of for','10 K=0\n20 FOR I=1 TO 5\n30 IF I=2 THEN 50\n40 NEXT I\n50 K=K+1: IF K<20 THEN 20\n60 PRINT "K";K'+R,'\nK20\n',ERRORS)
t('goto while head','10 K=0\n20 WHILE K<20\n30 K=K+1: IF K<20 THEN 20\n40 WEND\n50 PRINT "K";K'+R,'\nK20\n',ERRORS)
t('while one line','10 A=0\n20 WHILE A<3: A=A+1: PRINT "A";A: WEND: PRINT "END"'+R,'\nA1\nA2\nA3\nEND\n')
t('while one line false','10 WHILE 0=1: PRINT "BAD": WEND: PRINT "END"'+R,'\nEND\n','\nBAD')
t('while waits','10 WHILE INKEY()=0: WEND\n20 PRINT "KEYED"'+R+'\n@key x','\nKEYED\n')
t('while nested','10 I=0\n20 WHILE I<2\n30 J=0\n40 WHILE J<2\n50 PRINT I;J;" ";\n60 J=J+1\n70 WEND\n80 I=I+1\n90 WEND\n95 PRINT "E"'+R,'00 01 10 11 E')
t('while false skips nested','10 WHILE 0\n20 WHILE 1\n30 PRINT "BAD WEND"\n40 WEND\n50 WEND\n60 PRINT "OUT"'+R,'\nOUT\n','\nBAD')
t('for to max','10 FOR I=32766 TO 32767\n20 PRINT I\n30 NEXT I\n40 PRINT "E"'+R,'\n32767\nE\n','<FLOOD>')
t('bare next','10 FOR I=1 TO 2: PRINT I: NEXT\n20 PRINT "E"'+R,'\n1\n2\nE\n')
t('next var space colon','10 FOR I=1 TO 2: PRINT I: NEXT I : PRINT "E"'+R,'\n1\n2\nE\n')
t('step -','10 FOR I=3 TO 1 STEP -1: PRINT I;: NEXT I: PRINT'+R,'\n321\n')
t('empty print','10 PRINT "A"\n20 PRINT\n30 PRINT "B"'+R,'\nA\n\nB\n')
t('print ; before else','10 IF 1=1 THEN PRINT "A"; ELSE PRINT "B"\n20 PRINT "C"'+R,'\nAC\n')
t('end else','10 IF 1=2 THEN END ELSE PRINT "GO"\n20 IF 1=1 THEN END ELSE PRINT "BAD"'+R,'\nGO\nREADY',ERRORS)
t('end colon','10 PRINT "E": END : PRINT "BAD"'+R,(),[*ERRORS,'\nBAD'])
t('goto missing','10 GOTO 15\n20 PRINT "WRONG"'+R,'LINE NOT FOUND IN 10','\nWRONG')
t('if goto missing','10 IF 1=1 THEN 15\n20 PRINT "WRONG"'+R,'LINE NOT FOUND IN 10','\nWRONG')
t('on goto','10 X=2\n20 ON X GOTO 100,200\n100 PRINT "ONE": END\n200 PRINT "TWO"'+R,'\nTWO\n','\nONE\n')
t('on gosub rest','10 ON 1 GOSUB 100,200: PRINT "REST"\n20 END\n100 RETURN\n200 RETURN'+R,'\nREST\n')
t('dim big twice','10 DIM G(200)\n20 G(199)=7: PRINT G(199)'+R+R+'\nPRINT "ALIVE"','\nALIVE\n','<TIMEOUT>')
t('dim twice in run','10 DIM G(200)\n20 DIM G(200)\n30 PRINT "ALIVE"'+R,'\nALIVE\n','<TIMEOUT>')
t('dim resize after edit','10 DIM G(5)\n20 PRINT "OK"'+R+'\n10 DIM G(9)'+R,'\nOK\n',ERRORS)
t('sprite survives run','SDEF 1,1,2,3,4,5,6,7,8\n10 DIM A(3)\n20 SPRITE 1,0,0\n30 PRINT "SPR"'+R+R,'\nSPR\n',ERRORS)
t('poke/peek match','POKE 3000,65\nPRINT PEEK(3000)','\n65\n','<RC')
t('poke oob','POKE 30000,65\nPRINT "ALIVE"','\nALIVE\n','<RC')
t('long literal','A$="123456789012345678901234567890123456789"\nPRINT LEN(A$)','\n32\n',ERRORS)
t('read long string','10 DATA "123456789012345678901234567890123456","B"\n20 READ A$,B$: PRINT B$'+R,'\nB\n')
t('apostrophe in string','print "don\'t": print 5','\n5\n')
t('long line','10 PRINT "'+'A'*300+'"\nPRINT "ALIVE"','\nALIVE\n','<TIMEOUT>')
t('LOAD','@sd FOO.BAS 10 PRINT "FROM SD"\\n20 PRINT "LAST"\nLOAD "FOO.BAS"'+R,['\nFROM SD\n','\nLAST\n'])
t('LOAD no newline','@sd A.BAS 10 PRINT 123\nLOAD "A.BAS"\nLIST','\n10 PRINT 123\n')
t('SAVE LOAD','10 PRINT "RT"\nSAVE "X.BAS"\nNEW\nLOAD "X.BAS"'+R,'\nRT\n')
t('CHAIN','@sd B.BAS 10 PRINT "CH"\nCHAIN "B.BAS"','\nCH\n')
t('LOAD missing keeps prog','10 PRINT "KEPT"\nLOAD "NOPE"'+R,'\nKEPT\n')
t('CHAIN missing no autorun later','@sd A.BAS 10 PRINT "RAN"\nCHAIN "NOPE"\nLOAD "A.BAS"','LINES LOADED','\nRAN\n')
t('SAVE no name','10 PRINT 1\nSAVE\nPRINT "ALIVE"','\nALIVE\n',['<RC','<TIMEOUT>'])
t('SAVE in program','10 GOTO 20\n20 SAVE "P.BAS"\n30 PRINT 3'+R+'\nLIST\nNEW\nLOAD "P.BAS"\nLIST',['\n20 SAVE "P.BAS"\n30 PRINT 3\n','3 LINES LOADED'])
t('FILES','@sd BIG.BAS x\nFILES','BIG.BAS')
t('ESAVE ELOAD','10 PRINT "EE"\nESAVE\nNEW\nELOAD'+R,'\nEE\n')
t('ESAVE high line','40000 PRINT "EE"\nESAVE\nNEW\nELOAD'+R,'\nEE\n')
t('ESAVE in program','10 GOTO 20\n20 ESAVE\n30 PRINT "Z"'+R+'\nNEW\nELOAD','3 LINES LOADED')
t('ELOAD empty keeps prog','10 PRINT "KEPT"\nELOAD'+R,'\nKEPT\n')
t('ewrite eread','10 DIM A(300): A(0)=7: A(299)=-5: B=42: C$="HI": EWRITE 0,A(),B,C$'+R+'\nNEW\n10 DIM A(300): EREAD 0, A(), B, C$: PRINT A(0);A(299);B;C$'+R,'\n7-542HI\n',ERRORS)
t('eslot empty','EPARTITION 3\nPRINT ESLOT(0);ESLOT(2);ESLOT(3);ESLOT(-1)\nPRINT ESIZE()>1000',['\n00-1-1\n','\n1\n'],ERRORS)
t('eslot kinds','EPARTITION 3\nB=5: EWRITE 1,B\n10 PRINT 1\nESAVE 2\nPRINT ESLOT(0);ESLOT(1);ESLOT(2)','\n021\n',ERRORS)
t('elen','DIM A(10): B=1: EWRITE 0,A(),B\nPRINT ELEN(0)\nEPARTITION 2\n10 PRINT 1\nESAVE 1\nPRINT ELEN(0);ELEN(1)',['\n22\n','\n00\n'],ERRORS)
t('eread restores','B=5: A$="X": EWRITE 0,B,A$\nB=0: A$="": EREAD 0,B,A$: PRINT B;A$','\n5X\n',ERRORS)
t('elist data','B=5: EWRITE 0,B\nELIST','5 BYTES DATA',ERRORS)
t('dim over 255','10 DIM A(1000): A(999)=3: PRINT A(999)'+R,'\n3\n',ERRORS)
t('error eload data', 'B=5: EWRITE 0,B\nELOAD', '\nSLOT HOLDS DATA\n')
t('error elist data slot', 'B=5: EWRITE 0,B\nELIST 0', '\nSLOT HOLDS DATA\n')
t('error eread mismatch', 'B=5: EWRITE 0,B\nEREAD 0,B,C', '\nDATA DOES NOT MATCH\n')
t('error eread program', '10 PRINT 1\nESAVE\nEREAD 0,B', '\nDATA DOES NOT MATCH\n')
t('error eread empty', 'EREAD 0,B', '\nSLOT IS EMPTY\n')
t('error ewrite too big', 'EPARTITION 8\n10 DIM A(400): EWRITE 0,A()'+R, '\nTOO BIG FOR SLOT IN 10\n')
t('error ewrite no dim', 'EWRITE 0,Q()', '\nARRAY NOT DIMENSIONED\n')
t('error ewrite slot', 'EWRITE 5,B', '\nNO SUCH SLOT\n')
if not FILEIO:
    t('no sd card', 'LOAD "A.BAS"\nSAVE "B.BAS"', ['\nNOT AVAILABLE\nREADY.\nSAVE "B.BAS"\nNOT AVAILABLE\n'])
t('slots','EPARTITION 4\n10 PRINT "S2"\nESAVE 2\nNEW\nECHAIN 2','\nS2\n')
fill='\n'.join(f'{i} REM '+'X'*200 for i in range(10,50))
t('fill memory',fill+'\nNEW\n10 PRINT "OK"'+R,['OUT OF MEMORY\n','\nOK\n'],['<RC','<TIMEOUT>'])
t('circle edge','CIRCLE 100,220,20\nPRINT 1','\n1\n','<OOB')
t('line y224','LINE 0,224,200,224',(),'<OOB')
t('pixel wrap','PIXEL 300,10',(),'[P44',{'PIX':'1'})
t('locate off','LOCATE 40,3: PRINT "X"',(),'<OOB')
t('aread pin','A=AREAD(0)',(),'<pin 0 0>',{'PIN':'1'})
t('down arrow','PRINT 5\n@key PRINT 1\n@down\n@key 2\n','')
t('run line','10 PRINT "BAD"\n20 PRINT "GOOD"\nRUN 20','\nGOOD\n','\nBAD\n')
t('history after load','10 PRINT 1\nESAVE\nPRINT 9\nELOAD\n@key \x0b\n','')
t('tonew rest','10 T=MILLIS(): TONEW 0,500: IF MILLIS()-T>=500 THEN PRINT "WAITED"'+R,'\nWAITED\n')
t('string rel','IF "A"<"B" THEN PRINT "LT"','\nLT\n')
t('plot','PLOT X\nPRINT 1','\n1\n')
t('sin cos','PRINT SIN(90);SIN(-90);COS(180);COS(32700)','\n100-100-100')
t('data/restore','10 DATA 1,-2,"HI"\n20 READ A,B,C$: PRINT A;B;C$\n30 RESTORE: READ A: PRINT A'+R,'\n1-2HI\n1\n')
t('bye','10 PRINT 1\nBYE\nLIST\nPRINT 4','\n4\n')
D={0:'LANDER',1:'BOUNCE',2:'CIRC',3:'LINES',4:'SIER',5:'INV',6:'GOL',7:'ODE',8:'PIANO',9:'SFX',10:'SIMON',11:'JUKE',12:'MUSIC'}
for i in range(13): t('demo '+D[i],'DEMOS\n'+'@key s\n'*i+'@key \r\n@key x\n@esc\n@esc\nPRINT 4321','4321',[*ERRORS,'<OOB','<TIMEOUT>','<RC'])
t('ready after direct', 'PRINT 2+3', '\nPRINT 2+3\n5\nREADY.\n', ['\n>'])
t('ready own line', '10 PRINT 1;2;\nRUN\nPRINT 7;', ['\n12\nREADY.\n', '\n7\nREADY.\n'], ['2READY', '7READY'])
t('no ready after line', '10 PRINT 1\n20 PRINT 2\nLIST', '\n10 PRINT 1\n20 PRINT 2\nLIST\n')
t('direct read keeps place', '10 DATA 4,5\nREAD A: PRINT A\nREAD A: PRINT A', ['\n4\nREADY.\n', '\n5\nREADY.\n'])
t('inkey tab pages','10 K=INKEY(): IF K=0 THEN 10\n20 PRINT "K";K: IF K<>26 THEN 10'+R+'\n@tab\n@pgup\n@pgdn','\nK9\nK25\nK26\n',ERRORS)
t('esc stops inkey loop','10 K=INKEY(): IF K=0 THEN 10\n20 PRINT "GOT";K\nRUN\n@esc\nPRINT 77','BREAK IN 10',['GOT 27'])
for f in sorted(glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','programs','*.BAS'))):
    src = open(f).read()
    colour = 'PAPER ' in src   # for the colour card, which the PC rig hasn't: emulator/check.py runs it
    sound = re.search(r'PLAY \d,', src) is not None   # for the sound chip, likewise
    need = 'NO COLOUR CARD' if colour else 'NO SOUND CHIP' if sound else None
    t('prog '+os.path.basename(f),src.rstrip('\n')+'\nRUN\n'+('@key x\n' if 'INKEY' in src else '')+'@esc\n@esc\n@esc\nPRINT 4321',
      [need + ' IN', '4321'] if need else '4321',
      [e for e in ERRORS if not (need and e.startswith(need))]+['<OOB','<TIMEOUT>','<RC 3'])

# --- strings
t('string concat','A$="AB": B$=A$+"CD"+A$: PRINT B$','\nABCDAB\n')
t('string concat self','A$="X": A$=A$+A$: A$="<"+A$+">": PRINT A$','\n<XX>\n')
t('string concat cut at 32','A$="12345678901234567890": A$=A$+A$: PRINT LEN(A$);A$','\n3212345678901234567890123456789012\n')
t('string left/right/mid','A$="HELLO WORLD": PRINT LEFT$(A$,5);"/";RIGHT$(A$,5);"/";MID$(A$,5,3);"/";MID$(A$,7)','\nHELLO/WORLD/O W/WORLD\n')
t('string slice past end','A$="ABC": PRINT "<";LEFT$(A$,9);RIGHT$(A$,9);MID$(A$,2,9);MID$(A$,9);LEFT$(A$,0);RIGHT$(A$,0);">"','\n<ABCABCBC>\n')
t('string slice negative','PRINT LEFT$("ABC",-1)\nPRINT MID$("ABC",0)\nPRINT 5','\n5\n',['\nABC\n'])
t('string slice of full concat','A$="12345678901234567890123456789012": B$="Z"+RIGHT$(A$,2): PRINT B$: A$=LEFT$(A$,30)+RIGHT$(A$+"",2): PRINT A$',['\nZ12\n','\n12345678901234567890123456789012\n'])
t('string nested','A$="ABCDEF": PRINT LEFT$(RIGHT$(MID$(A$+"GH",2),6),2)','\nCD\n')
t('string blanks','A$ = LEFT$ ( "ABCD" , 1 + 1 ) + "E" : PRINT A$ + "F"','\nABEF\n')
t('string chr/asc','PRINT CHR$(65)+CHR$(66);ASC("C");ASC("");CHR(68)','\nAB670D\n')
t('string chr bad','PRINT CHR$(300)','VALUE OUT OF RANGE\n')
t('string str/val','A=-42: A$=STR$(A): PRINT A$;LEN(A$);VAL(A$)+2;VAL("12AB");VAL("X");VAL(STR$(-32767-1))','\n-423-40120-32768\n')
t('string len expr','A$="AB": PRINT LEN(A$+"CDE")','\n5\n')
t('string compare exprs','10 A$="YES"\n20 IF LEFT$(A$,1)="Y" THEN PRINT "Y1"\n30 IF "N"+"O"=A$ THEN PRINT "BAD"\n40 IF A$<>"NO" AND LEN(A$)=3 THEN PRINT "Y2" ELSE PRINT "BAD"\n50 IF A$="Q" OR A$="YES" PRINT "Y3"'+R,['\nY1\n','\nY2\n','\nY3\n'],'\nBAD')
t('string compare as number','A$="B": X=(A$="B")+(A$>"A"): PRINT X','\n2\n')
t('string compare long nested','A$="B": IF (LEFT$(A$,A$="B")="B") THEN PRINT "OK"','\nOK\n')
t('string while','10 A$="A"\n20 WHILE LEN(A$)<4: A$=A$+"B": WEND\n30 WHILE A$<>"": PRINT A$;".";: A$=MID$(A$,2): WEND'+R,'\nABBB.BBB.BB.B.')
t('string reverse','10 INPUT A$\n20 FOR I=LEN(A$) TO 1 STEP -1: PRINT MID$(A$,I,1);: NEXT I'+R+'\nHELLO','\nOLLEH')
t('string into array/index','DIM A(5): A(VAL("3"))=ASC("Z"): PRINT A(3)','\n90\n')
t('string print long literal','PRINT "1234567890123456789012345678901234567890"+"!"','\n1234567890123456789012345678901234567890!')
t('string type errors','PRINT "A"+1\nA$=5\nPRINT 1+"A"\nPRINT ASC(5)\nA=A$\nPRINT 77','\n77\n',['\n1\n','\n6\n'])
t('string error keeps value','A$="KEEP": A$="X"+LEFT$("Q",1/0)\nPRINT A$','\nKEEP\n')
t('string unclosed','PRINT LEFT$("ABC",2\nPRINT LEFT$("ABC")\nPRINT 78',['SYNTAX ERROR\n','\n78\n'])
t('deep parens','PRINT '+'('*120+'1'+')'*120+'\nPRINT 79','\n79\n','<RC')
t('many minus','PRINT '+'-'*200+'1\nPRINT '+'-'*3+'1\nPRINT 5-3',['\n1\n','\n-1\n','\n2\n'],'<RC')
# --- line editing
SCREEN = {'SCREEN': '1'}
P10 = '10 PRINT "HELO"\n'
t('edit insert', P10+'EDIT 10\n@left 2\n@key L\n@enter\nLIST'+R, ['\n10 PRINT "HELLO"\n', '\nHELLO\n'])
t('edit screen', P10+'CLS\nEDIT 10\n@left 2\n@key L\n@left 9\n@right 1', 'EDIT 10\n10 PRINT "HELLO"\n', env=SCREEN)
t('edit backspace mid', P10+'CLS\nEDIT 10\n@left 3\n@bs 1\n@key xy\n@enter\nLIST', ['EDIT 10\n10 PRINT "HXYLO"\n', '\n10 PRINT "HxyLO"\n'.upper()], env=SCREEN)
t('edit esc keeps line', P10+'CLS\nEDIT 10\n@bs 5\n@esc\n@enter\nLIST', ['<SCREEN>\nREADY.\nEDIT 10\n\nLIST\n10 PRINT "HELO"\n'], env=SCREEN)
t('edit number copies', P10+'EDIT 10\n@left 13\n@bs 2\n@key 20\n@enter\nLIST', '\n10 PRINT "HELO"\n20 PRINT "HELO"\n')
t('edit missing', 'EDIT 10\nEDIT\nPRINT 5', ['LINE NOT FOUND\n', 'SYNTAX ERROR\n', '\n5\n'])
t('edit keeps lower case', '10 PRINT ASC("a")\nEDIT 10\n@left 1\n@right 1\n@enter'+R, '\n97\n')
t('edit high line', '40000 PRINT 7\nEDIT 40000\n@bs 1\n@key 8\n@enter\nLIST', '\n40000 PRINT 8\n')
t('edit left past start', P10+'EDIT 10\n@left 90\n@key 2\n@enter\nLIST', '\n210 PRINT "HELO"\n')
t('edit longest line', '10 REM '+'A'*242+'B\nEDIT 10\n@bs 1\n@key C\n@enter\nLIST', 'A'*100+'C\n')
LONG = '10 REM '+'ABCDEFGHIJ'*12
def rows(text, w=34): return '\n'.join(text[i:i+w] for i in range(0, len(text), w))+'\n'
t('edit wrapped insert', LONG+'\nCLS\nEDIT 10\n@left 117\n@key 123', '<SCREEN>\nREADY.\nEDIT 10\n'+rows('10 REM ABC123DEFGHIJ'+'ABCDEFGHIJ'*11), env=SCREEN)
t('edit wrapped delete', LONG+'\nCLS\nEDIT 10\n@left 115\n@bs 5', '<SCREEN>\nREADY.\nEDIT 10\n'+rows('10 REM '+('ABCDEFGHIJ'*12)[5:]), env=SCREEN)
t('edit wrapped at bottom', LONG+'\nCLS\nLOCATE 26,0\nEDIT 10\n@left 120\n@key ZZ\n@enter\nPRINT 5', rows('10 REM ZZ'+'ABCDEFGHIJ'*12)+'PRINT 5\n5\nREADY.\n', env=SCREEN)
t('edit exact row', 'CLS\nPRINT "'+'X'*26+'"', '<SCREEN>\nREADY.\nPRINT "'+'X'*26+'"\n'+'X'*26+'\nREADY.\n', env=SCREEN)
t('history edit', 'CLS\nPRINT 12\n@up\n@left 1\n@key 3\n@enter', 'PRINT 12\n12\nREADY.\nPRINT 132\n132\nREADY.\n', env=SCREEN)
t('history shorter line', 'CLS\nPRINT 1\n@key PRINT 1234567\n@up', '1\nREADY.\nPRINT 1\n\n', env=SCREEN)
t('input editing', '10 INPUT "N";A\n20 PRINT A'+R+'\n@key 13\n@left 1\n@key 2\n@enter', '\n123\n')
t('inkey arrows', '10 K=INKEY(): IF K=0 THEN 10\n20 PRINT "K";K'+R+'\n@left 1'+R+'\n@right 1'+R+'\n@bs 1', ['\nK29\n', '\nK28\n', '\nK8\n'])
t('scroll small font', 'SETTINGS\n@key    \n@esc\nFOR I=1 TO 45: PRINT I: NEXT I\nPRINT "END"', ['44\n45\nREADY.\nPRINT "END"\nEND\nREADY.\n'], ['<OOB'], env=SCREEN)
# --- error messages
def e(name, prog, msg, no=()): t('error '+name, prog, msg, no)
e('divide', '10 A=0\n20 PRINT 5/A\n30 PRINT "NO"'+R, '\nDIVISION BY ZERO IN 20\nREADY.', '\nNO')
e('direct', 'PRINT 1/0', '\nDIVISION BY ZERO\nREADY.')
e('first wins', 'DIM A(3)\nPRINT 1/0+A(9)+"X"', 'DIVISION BY ZERO\n')
e('not lost in index', 'DIM A(3): X=1/0+A(1)\nPRINT 5', ['DIVISION BY ZERO\n', '\n5\n'])
e('marker', '10 PRINT 1,,2'+R, '\nSYNTAX ERROR IN 10\n10 PRINT 1,^,2\nREADY.')
e('marker at end', '10 A='+R, 'SYNTAX ERROR IN 10\n10 A=^\n')
e('listing intact', '10 PRINT 1,,2'+R+'\nLIST', '\n10 PRINT 1,,2\n')
e('command', '10 PRNT 5'+R+'\nHELLO', ['UNKNOWN COMMAND IN 10\n10 ^PRNT 5\n', '\nUNKNOWN COMMAND\nREADY.'])
e('function', 'PRINT FOO(1)', 'UNKNOWN FUNCTION\n')
e('number expected', 'PRINT 1+"A"\nA=B$', 'NUMBER EXPECTED\nREADY.\nA=B$\nNUMBER EXPECTED\n')
e('string expected', 'A$=5\nPRINT "A"+1\nIF A$=5 THEN PRINT 1', ['\nA$=5\nSTRING EXPECTED\n', 'STRING EXPECTED\nREADY.\nIF A$=5 THEN PRINT 1\nSTRING EXPECTED\n'])
e('big', 'PRINT 65536\nPRINT 99999\nPRINT 32767', ['\nPRINT 65536\nNUMBER TOO BIG\n', '\nPRINT 99999\nNUMBER TOO BIG\n', '\n32767\n'])
e('memory', '10 DIM A(255): DIM B(255): DIM C(255): DIM D(255): DIM E(255): DIM F(255)\n20 DIM G(255): DIM H(255)\n30 DIM I(5)'+R, 'TOO MANY ARRAYS IN 30\n')
e('nesting', '10 GOSUB 10'+R, 'NESTED TOO DEEP IN 10\n')
e('no loop', 'NEXT I\nRETURN\nWEND\nWHILE 0', ['NEXT WITHOUT FOR\n', 'RETURN WITHOUT GOSUB\n', 'WEND WITHOUT WHILE\n', 'WHILE WITHOUT WEND\n'])
e('while line', '10 WHILE 0\n20 PRINT 1'+R, 'WHILE WITHOUT WEND IN 10\n')
e('data', '10 DATA 1\n20 READ A\n30 READ A'+R+'\n10 DATA "X"'+R, ['OUT OF DATA IN 30\n', 'BAD DATA IN 20\n'])
e('arrays', '10 PRINT Q(1)'+R+'\n10 DIM Q(3): Q(3)=1'+R+'\n10 DIM Q(3): DIM Q(4)'+R, ['ARRAY NOT DIMENSIONED IN 10\n', 'INDEX OUT OF RANGE IN 10\n', 'ARRAY ALREADY DIMENSIONED IN 10\n'])
e('sprite', 'SPRITE 9,0,0\nSDEF 300,1', ['SPRITE NOT DEFINED\n', 'VALUE OUT OF RANGE\n'])
e('values', 'PRINT SQR(-1)\nPRINT PEEK(-1)\nDIM A(0)\nPRINT MID$("A",0)', 'VALUE OUT OF RANGE\nREADY.\nPRINT MID$("A",0)\nVALUE OUT OF RANGE\n')
e('slots', 'ESAVE 5\nELOAD', ['NO SUCH SLOT\n', 'SLOT IS EMPTY\n'])
e('files', 'LOAD "NOPE"\nSAVE\nLOAD "MUCHTOOLONGNAME.BAS"', ['FILE NOT FOUND\n', 'BAD FILE NAME\nREADY.\nLOAD', 'BAD FILE NAME\nREADY.\n'])
e('line number', '65535 PRINT 1\n99999 PRINT 1', 'BAD LINE NUMBER\nREADY.\n99999 PRINT 1\nBAD LINE NUMBER\n')
e('after print ;', '10 PRINT "AB";\n20 PRINT 1/0'+R, '\nAB\nDIVISION BY ZERO IN 20\n')
t('break shows line', '10 GOTO 10'+R+'\n@esc', '\nBREAK IN 10\nREADY.')
# --- INPUT asks again
t('input retry', '10 INPUT "AGE: ";A\n20 PRINT "GOT";A'+R+'\nABC!\n\n7 8\n1/0\n42', ['AGE: ?ABC!\nNUMBER EXPECTED. TRY AGAIN.\nAGE: ?\nNUMBER EXPECTED. TRY AGAIN.\nAGE: ?7 8\n', '\nGOT42\n'])
t('input too big', '10 INPUT A\n20 PRINT "GOT";A'+R+'\n99999\n40000\n-40000\n-32768', ['?99999\nNUMBER TOO BIG. TRY AGAIN.\n?40000\nNUMBER TOO BIG. TRY AGAIN.\n?-40000\nNUMBER TOO BIG. TRY AGAIN.\n?-32768\nGOT-32768\n'])
t('input expression ok', '10 INPUT A: PRINT "GOT";A'+R+'\n 2 * 3 + 1 ', '\nGOT7\n')

# --- Tokens: keywords are stored as one byte and spelled out again by LIST
TOK = '10 FOR I=1TO3:PRINT I;:NEXT\n20 IF A$="" THEN PRINT "TO PRINT REM";A$ELSE PRINT "N"\n30 REM PRINT GOTO stays\n40 DATA PRINT,"IF"\n50 X=$ABC+$DEF: PRINT X;CHR(65);LEFT$("ORBIT",2)\n60 TONE 440,1: DWRITE 13,HIGH: PRINT 5 AND 3 OR 8\n'
t('token list', TOK+'LIST', '\n'+TOK.upper())
t('token run', TOK+'RUN', '\n123TO PRINT REM\n'+str(0xABC+0xDEF)+'AOR\n9\n')
t('token no spaces', '10 A=1:B=3:C=1:FORI=ATOBSTEPC:PRINTI;:NEXTI'+R, '\n123\n', ERRORS)
t('token edit', '10 PRINT "HI";LEN("AB")\nEDIT 10\n@key 1\n@enter\nLIST'+R, ['\n10 PRINT "HI";LEN("AB")1\n'])
t('token marker', '10 PRINT 1:GOTO 1+'+R, 'SYNTAX ERROR IN 10\n10 PRINT 1:GOTO 1+^\n')
t('token save size', '10 PRINT "A"\n20 GOSUB 10: RETURN\nESAVE\nNEW\nELOAD\nLIST', '\n10 PRINT "A"\n20 GOSUB 10: RETURN\n')
t('token file name', '@sd ORBIT.BAS 10 PRINT "ORB"\nLOAD ORBIT.BAS'+R, '\nORB\n')
t('token while wend', '10 I=0: WHILE I<3: I=I+1: WEND: PRINT I\n20 WHILE 0\n30 PRINT "NO"\n40 WEND: PRINT "OK"'+R, ['\n3\n', '\nOK\n'], '\nNO\n')
t('token read data', '10 DATA 4,"X Y"\n20 READ A,B$: PRINT A;B$'+R, '\n4X Y\n')
t('token input', '10 INPUT A: PRINT "GOT";A'+R+'\nABS(-4)', '\nGOT4\n')

# --- WORDPRO and SHEET, the apps built into the firmware
W = 'WORDPRO\n'
t('wordpro wrap', W+'@key The quick brown fox jumps over the lazy dog and runs.', '<SCREEN>\n WORDPRO\nTHE QUICK BROWN FOX JUMPS OVER THE\nLAZY DOG AND RUNS.\n\n', env=SCREEN)
t('wordpro join', W+'@key AB\n@enter\n@key CD\n@left 2\n@bs 1', '\nABCD\n', '\nCD\n', env=SCREEN)
t('wordpro unwrap', W+'@key '+'A'*29+' BBBBB\n@left 30\n@bs 2', '\n'+'A'*27+' BBBBB\n', '\nBBBBB\n', env=SCREEN)
t('wordpro up down', W+'@key ONE\n@enter\n@key TWO\n@enter\n@key THREE\n@up\n@up\n@key X\n@down\n@down\n@key Y', '\nONEX\nTWO\nTHRYEE\n', env=SCREEN)
t('wordpro tab', W+'@key A\n@tab\n@key B', '\nA   B\n', env=SCREEN)
t('wordpro page down', W+''.join('@key L%d\n@enter\n' % i for i in range(40))+'@pgup\n@pgup\n@key TOP', '\nTOPL0\n', env=SCREEN)
t('wordpro scroll', W+''.join('@key L%d\n@enter\n' % i for i in range(40))+'@key END', ['\nL39\nEND\n', ' WORDPRO\nL15\n'], ['\nL14\n'], env=SCREEN)
t('wordpro words', W+'@key one two  three\n@esc\n@key w', '3 WORDS, 14 CHARACTERS', env=SCREEN)
t('wordpro save load', W+'@key SAVED TEXT\n@esc\n@key s\n@esc\n@key n\n@esc\n@key l', ['\nSAVED TEXT\n', 'FREE\n'], env=SCREEN)
t('wordpro slot', W+'@key SAVED TEXT\n@esc\n@key s\n@esc\n@key q\nELIST', '\n0: 16 BYTES DATA\n')
t('wordpro asks', W+'@key X\n@esc\n@key q\n@key n\n@key Y', '\nXY\n', env=SCREEN)
t('wordpro not a document', 'B=5: EWRITE 0,B\n'+W+'@esc\n@key l', 'NO DOCUMENT THERE', env=SCREEN)
t('wordpro replace program', '10 PRINT 1\nESAVE\n'+W+'@key X\n@esc\n@key s', 'A PROGRAM IS THERE. REPLACE? Y/N', env=SCREEN)
t('wordpro keeps program', '10 PRINT "KEPT"\n'+W+'@key HELLO\n@esc\n@key q\n@key y'+R, '\nKEPT\n')
t('wordpro no memory', f'10 DIM A({2750 if FILEIO else 3300})\nRUN\n'+W, '\nOUT OF MEMORY\n')
t('jukebox tunes', 'DEMOS\n@key '+'s'*15+'\n@enter\n@key 9\n@wait 2000\n',
  ['\n 9 THE BLUE DANUBE    STRAUSS\n', 'PRESS 1-9'], ERRORS, env=SCREEN)
t('point', 'CLS: PIXEL 205,220: PRINT POINT(205,220);POINT( 204 , 220 );POINT(-1,5);POINT(300,5)\nPIXEL 205,220,2: PRINT POINT(205,220)', ['1000\n', '\n0\n'], ERRORS)
t('point syntax', 'PRINT POINT(1)', 'SYNTAX ERROR')
# Every demo in DEMOS loads and runs for a while without an error, then Esc stops it.
# The names are taken in menu order, with sound on, as the default build has it.
_names = dict(re.findall(r'static const char (demo\w*_name)\[\] PROGMEM = "(.+?)";', SKETCH))
_order = re.search(r'demo_names\[NUM_DEMOS\] PROGMEM = \{(.*?)\};', SKETCH, re.S).group(1)
DEMO_NAMES = [_names[n] for n in re.findall(r'demo\w*_name', _order)]
_not_break = [e for e in ERRORS if not e.startswith('BREAK')]
_answers = {'CLOCK': '10\n30\n', 'HI-LO': '50\n', 'ARTILLERY': '45\n60\n'}   # demos that start with INPUT
_progs = re.search(r'demo_progs\[NUM_DEMOS\] PROGMEM = \{(.*?)\};', SKETCH, re.S).group(1)
_first = {p: re.search(r'static const char ' + p + r'\[\] PROGMEM =\s*"(.*?)\\n"', SKETCH).group(1).replace('\\"', '"')
          for p in re.findall(r'prog_\w+', _progs)}
DEMO_FIRST = [_first[p] for p in re.findall(r'prog_\w+', _progs)]   # each demo's first line
for i, name in enumerate(DEMO_NAMES):
    # S moves down the menu; in fives, as 15 keys at once would fill the keyboard's buffer
    keys = ''.join(f'@key {"s" * min(5, i - j)}\n@wait 300\n' for j in range(0, i, 5))
    t('demo ' + name.lower(), 'DEMOS\n' + keys + '@enter\n' + _answers.get(name, '@wait 3000\n') + '@esc\nLIST 10,10\n',
      '\n' + DEMO_FIRST[i] + '\n', _not_break + ['<RC', '<TIMEOUT>', '<OOB'])
S = 'SHEET\n'
t('sheet label spills', S+'@key Monthly budget\n@down', '\n 1 MONTHLY BUDGET\n', env=SCREEN)
t('sheet label cut', S+'@key Monthly budget\n@tab\n@key 5\n@down', '\n 1 MONTHLY      5\n', env=SCREEN)
t('sheet label uncut', S+'@key Monthly budget\n@tab\n@key 5\n@down\n@up\n@bs 1', '\n 1 MONTHLY BUDGET\n', env=SCREEN)
t('sheet label scrolled', S+'@key Monthly budget\n@right 4', '\n 1  BUDGET\n', env=SCREEN)
t('sheet sums', S+'@key Rent\n@tab\n@key 450.50\n@down\n@key =b1*2\n@down\n@key =sum(b1:b2)\n@down\n@key =avg(b1:b3)\n@down',
  '\n 1 RENT    450.50\n 2            901\n 3        1351.50\n 4            901\n', env=SCREEN)
t('sheet rounding', S+'@key 1.5\n@down\n@key =a1*a1\n@down\n@key =avg(a1:a2)\n@down\n@key =10/3\n@down\n@key =-(2+1)*-2\n@down',
  '\n 1    1.50\n 2    2.25\n 3    1.88\n 4    3.33\n 5       6\n', env=SCREEN)
t('sheet min max', S+'@key 4\n@down\n@key -2\n@down\n@key 9\n@down\n@key =min(a1:a3)\n@down\n@key =max(a3:a1)\n@down', '\n 4      -2\n 5       9\n', env=SCREEN)
t('sheet errors', S+'@key =1/0\n@down\n@key =a1+1\n@down\n@key 12345678\n@down\n@key =99999*99999\n@down\n@key 99999999\n@down\n@key =a1+\n@enter', ['\n 1   ERROR\n 2   ERROR\n 3 #######\n 4   ERROR\n 5   ERROR\n', 'NOT A FORMULA. PRESS A KEY'], env=SCREEN)
t('sheet circular', S+'@key =b1+1\n@tab\n@key =a1+1\n@tab\n@key 5\n@down', '\n 1   ERROR  ERROR      5\n', env=SCREEN)
t('sheet recalc', S+'@key 5\n@down\n@key =a1*3\n@down\n@up\n@up\n@key 7\n@down', '\n 1       7\n 2      21\n', env=SCREEN)
t('sheet edit', S+'@key 5\n@down\n@up\n@enter\n@key 0\n@enter', '\n 1      50\n', env=SCREEN)
t('sheet clear', S+'@key 5\n@down\n@key =a1\n@down\n@up\n@up\n@bs 1', ['\n 1\n 2       0\n', '<SCREEN>\nA1\n'], env=SCREEN)
t('sheet scroll', S+'@right 5\n@key X\n@enter', ['\n      C      D      E      F\n', '\n 1 '+' '*21+'X\n'], env=SCREEN)
t('sheet label', S+'@key 12 apples\n@down', '\n 1 12 APPLES\n', env=SCREEN)
t('sheet save load', S+'@key 5\n@down\n@key =a1*2\n@down\n@esc\n@key s\n@esc\n@key n\n@esc\n@key l', '\n 1       5\n 2      10\n', env=SCREEN)
t('sheet not a sheet', S+'@esc\n@key l', 'NO SHEET THERE', env=SCREEN)
t('sheet keeps program', '10 PRINT "KEPT"\n'+S+'@key 1\n@down\n@esc\n@key q\n@key y'+R, '\nKEPT\n')
# The colour card: none on the PC rig, so the TV is the display, the commands that need the
# card say so, and the TV carries on. SCREEN is gone: the display is chosen at power-on.
t('colour no card', 'INK 3\nBORDER 2\nPRINT "STILL ON TV"\nSCREEN 1',
  ['INK 3\nNO COLOUR CARD\nREADY.\nBORDER 2\nNO COLOUR CARD\n', '\nSTILL ON TV\n', 'SCREEN 1\nUNKNOWN COMMAND'], ['SYNTAX'])
t('colour ranges', 'INK 16\nPAPER -1', 'INK 16\nVALUE OUT OF RANGE\nREADY.\nPAPER -1\nVALUE OUT OF RANGE\n')
t('colour in a program', '10 PAPER 1\n20 PRINT "NO"\nLIST'+R, ['10 PAPER 1\n20 PRINT "NO"\n', 'NO COLOUR CARD IN 10\n'])
t('colour words', '10 INK 1:PAPER 2:BORDER 3:A=INKEY\nLIST', '10 INK 1:PAPER 2:BORDER 3:A=INKEY\n')
t('colour screen size', 'PRINT SCRW;" ";SCRH', '\n34 28\n')
t('screen size in pixels', 'PRINT PIXW();" ";PIXH;" ";PIXW()/SCRW()', '\n208 224 6\n')
# The clock chip (Rev 2's DS1307). With none, as on the Rev 1 board, TIME$ and DATE$ are ""
# and HOUR() and the rest -1, so a program can tell; TIME and DATE say so. RTC= gives the
# PC rig (and emulator/check.py the emulator) a clock that starts at that time.
CLK = {'RTC': '2026-12-29T10:00:00'}
t('clock none', 'PRINT "[";TIME$;"][";DATE$;"]"\nPRINT HOUR();" ";YEAR()\nTIME 1,2\nDATE 1,1,2027',
  ['\n[][]\n', '\n-1 -1\n', 'TIME 1,2\nNO CLOCK\n', 'DATE 1,1,2027\nNO CLOCK\n'])
t('clock read', 'PRINT DATE$\nPRINT YEAR();" ";MONTH();" ";DAY();" ";HOUR()\nPRINT LEN(TIME$);" ";MID$(TIME$,3,1)',
  ['\nTUE 29 DEC 2026\n', '\n2026 12 29 10\n', '\n8 :\n'], ERRORS, env=CLK)
t('clock set', 'TIME 12,0,0\nDATE 28,2,2028\nPRINT DATE$;" ";HOUR()\nDATE 29,2,2028\nPRINT DATE$\nTIME 7,5\nPRINT LEFT$(TIME$,5)',
  ['\nMON 28 FEB 2028 12\n', '\nTUE 29 FEB 2028\n', '\n07:05\n'], ERRORS, env=CLK)
t('clock ranges', 'TIME 24,0\nTIME 0,60\nTIME -1,0\nTIME 1,2,60\nDATE 0,1,2027\nDATE 1,13,2027\nDATE 1,1,1999\nDATE 1,1,2100\nDATE 29,2,2027\nDATE 31,4,2027',
  ['TIME 24,0\nVALUE OUT OF RANGE', 'TIME 0,60\nVALUE OUT OF RANGE', 'TIME -1,0\nVALUE OUT OF RANGE', 'TIME 1,2,60\nVALUE OUT OF RANGE',
   'DATE 0,1,2027\nVALUE OUT OF RANGE', 'DATE 1,13,2027\nVALUE OUT OF RANGE', 'DATE 1,1,1999\nVALUE OUT OF RANGE',
   'DATE 1,1,2100\nVALUE OUT OF RANGE', 'DATE 29,2,2027\nVALUE OUT OF RANGE', 'DATE 31,4,2027\nVALUE OUT OF RANGE'], 'NO CLOCK', env=CLK)
t('clock syntax', 'TIME 1\nTIME 1,2,3,4\nDATE 1,2\nPRINT LEN(TIME$())', ['\n8\n', 'TIME 1\nSYNTAX ERROR', 'TIME 1,2,3,4\nSYNTAX ERROR', 'DATE 1,2\nSYNTAX ERROR'], env=CLK)
t('clock words', '10 TIME 1,2:DATE 3,4,2027:A$=TIME$+DATE$:H=HOUR()+MINUTE()+SECOND()+DAY()+MONTH()+YEAR()\nLIST',
  '\n10 TIME 1,2:DATE 3,4,2027:A$=TIME$+DATE$:H=HOUR()+MINUTE()+SECOND()+DAY()+MONTH()+YEAR()\n')
t('clock in a program', '10 DATE 3,4,2027\n20 PRINT DATE$;" ";LEFT$(TIME$,2)'+R, '\nSAT 03 APR 2027 10\n', ERRORS, env=CLK)
# CLOCK reads the chip, with no questions, and ticks along
_i = DEMO_NAMES.index('CLOCK')
t('demo clock chip', 'DEMOS\n' + ''.join(f'@key {"s" * min(5, _i - j)}\n@wait 300\n' for j in range(0, _i, 5)) + '@enter\n@wait 3000\n@esc\nLIST 10,10\n',
  '\n' + DEMO_FIRST[_i] + '\n', _not_break + ['<RC', '<TIMEOUT>', '<OOB', 'HOUR (0-23)'], env=CLK)

# The sound chip. The PC rig has none, as the Rev 1 board: SOUND plays on the speaker, one
# note after another, ENVELOPE does nothing, PLAY says NO SOUND CHIP and PLAYING() is 0.
# emulator/check.py tests the card itself (SOUND_CASES).
t('sound words', '10 SOUND 1,440,100,9:PLAY 0,"T120 CDE":ENVELOPE 2,1,5,6,7,8:QUIET:PRINT PLAYING(0)\nLIST',
  '\n10 SOUND 1,440,100,9:PLAY 0,"T120 CDE":ENVELOPE 2,1,5,6,7,8:QUIET:PRINT PLAYING(0)\n')
t('sound none', 'SOUND 0,440,50\nSOUND 3,0,50\nENVELOPE 1,3,0,0,0,0\nPLAY 0,"C"\nPRINT PLAYING(0);PLAYING(3)\nQUIET\nPRINT "OK"',
  ['PLAY 0,"C"\nNO SOUND CHIP', '\n00\n', 'QUIET\nREADY.\nPRINT "OK"\nOK\n'], [e for e in ERRORS if not e.startswith('NO SOUND CHIP')])
t('sound ranges', 'SOUND 4,1,1\nSOUND 0,-1,1\nSOUND 0,1,-1\nSOUND 0,1,1,16\nENVELOPE 0,0,0,0,16,0\nENVELOPE 0,4,0,0,0,0\nPLAY -1,"C"\nPRINT PLAYING(4)',
  ['SOUND 4,1,1\nVALUE OUT', 'SOUND 0,-1,1\nVALUE OUT', 'SOUND 0,1,-1\nVALUE OUT', 'SOUND 0,1,1,16\nVALUE OUT',
   'ENVELOPE 0,0,0,0,16,0\nVALUE OUT', 'ENVELOPE 0,4,0,0,0,0\nVALUE OUT', 'PLAY -1,"C"\nVALUE OUT', 'PRINT PLAYING(4)\nVALUE OUT'])
t('sound syntax', 'SOUND 0,1\nSOUND 0,1,2,3,4\nENVELOPE 0,1,2,3,4\nPLAY "C"\nPLAY 0,1\nQUIET 0',
  ['SOUND 0,1\nSYNTAX', 'SOUND 0,1,2,3,4\nSYNTAX', 'ENVELOPE 0,1,2,3,4\nSYNTAX', 'PLAY "C"\nNUMBER EXPECTED', 'PLAY 0,1\nSTRING EXPECTED', 'QUIET 0\nSYNTAX'])
