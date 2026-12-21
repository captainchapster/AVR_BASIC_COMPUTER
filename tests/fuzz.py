"""Random-program fuzzer: looks for hangs, crashes and off-screen writes. usage: fuzz.py EXE SEED SECONDS."""
import os,random,subprocess,sys,time
exe,seed=sys.argv[1],int(sys.argv[2]); rnd=random.Random(seed); end=time.time()+int(sys.argv[3])
def e(d=0):
    if d>=3: return rnd.choice(['0','1','2','7','200','224','300','A','B','I','X','$1F'])
    k=rnd.randrange(12 if d<3 else 4)
    return [str(rnd.choice([0,1,2,5,10,200,223,224,255,300,32767])),rnd.choice('ABIX'),'-'+str(rnd.randrange(9)),'$FF',
        f'{e(d+1)}{rnd.choice("+-*/%")}{e(d+1)}',f'({e(d+1)})',f'A({e(d+1)})',f'{rnd.choice(["ABS","RND","SQR","SGN","SIN","COS","PEEK","CHR"])}({e(d+1)})',
        f'{e(d+1)} {rnd.choice(["AND","OR"])} {e(d+1)}',f'{e(d+1)}{rnd.choice(["=","<",">","<>","<=",">="])}{e(d+1)}','LEN(A$)',f'{e(d+1)} * {e(d+1)}'][k]
ln=lambda: str(rnd.randrange(1,16)*10)
def sx(d=0):  # string expression
    k=rnd.randrange(9 if d<3 else 3)
    return [lambda:'A$',lambda:'B$',lambda:'"'+'Q'*rnd.randrange(36)+'"',lambda:f'{sx(d+1)}+{sx(d+1)}',lambda:f'LEFT$({sx(d+1)},{e(2)})',lambda:f'RIGHT$({sx(d+1)},{e(2)})',
        lambda:f'MID$({sx(d+1)},{e(2)},{e(2)})',lambda:f'STR$({e(2)})',lambda:f'CHR$({e(2)})'][k]()
def st(d=0):
    k=rnd.randrange(34)
    s=[lambda:f'{rnd.choice("AB")}$={sx()}',lambda:f'IF {sx()}{rnd.choice(["=","<",">"])}{sx()} THEN {ln()}',lambda:f'PRINT {sx()};{rnd.choice(["LEN","ASC","VAL"])}({sx()})',lambda:f'{rnd.choice("ABIX")}={e()}',lambda:f'PRINT {e()};{e()}',lambda:f'PRINT "Q:\'";A$;',lambda:f'GOTO {ln()}',lambda:f'GOSUB {ln()}',lambda:'RETURN',
      lambda:f'FOR I={e()} TO {e()}',lambda:'NEXT I',lambda:'NEXT',lambda:f'WHILE {e()}',lambda:'WEND',lambda:f'DIM A({rnd.randrange(1,256)})',lambda:f'A({e()})={e()}',
      lambda:f'LINE {e()},{e()},{e()},{e()},{rnd.randrange(3)}',lambda:f'BOX {e()},{e()},{e()},{e()}',lambda:f'CIRCLE {e()},{e()},{e()}',lambda:f'PIXEL {e()},{e()}',
      lambda:f'LOCATE {e()},{e()}',lambda:f'A$="{"Z"*rnd.randrange(45)}"',lambda:'IF A$="ZZ" THEN '+(st(d+1) if d<2 else 'END'),lambda:f'IF {e()} THEN {st(d+1) if d<2 else ln()} ELSE {st(d+1) if d<2 else ln()}',
      lambda:'INPUT A',lambda:'INPUT B$',lambda:'READ B',lambda:'RESTORE',lambda:f'DATA {e()},"A",{e()}',lambda:f'ON {e()} GOSUB {ln()},{ln()}',lambda:'REM WEND "',
      lambda:f'SDEF {rnd.randrange(20)},1,2,3,4,5,6,7,8',lambda:f'SPRITE {rnd.randrange(20)},{e()},{e()},2',lambda:rnd.choice(['ESAVE','ELOAD','SAVE "A"','LOAD "A"','CHAIN "A"','MEM','LIST','DELAY 5','TONEW 0,5','PLOT X*2','STOP'])][k]
    return s()
n=0; found={}; env=dict(os.environ,KEYWAIT="3000")
while time.time()<end:
    p=[f'{i*10} '+': '.join(st() for _ in range(rnd.randrange(1,4))) for i in range(1,16)]
    typed=[': '.join(st() for _ in range(2)) for _ in range(2)]
    keys=[]
    for _ in range(3):   # line editing, ending with Enter
        keys+=[rnd.choice([f'EDIT {ln()}','@up','@key PRINT "'+'W'*rnd.randrange(240)])]
        keys+=[rnd.choice([f'@left {rnd.randrange(1,260)}',f'@right {rnd.randrange(1,260)}',f'@bs {rnd.randrange(1,60)}','@key '+'M'*rnd.randrange(1,90),'@up','@esc']) for _ in range(rnd.randrange(6))]+['@enter','@esc','@esc']
    font=['SETTINGS','@key '+' '*rnd.randrange(4),'@esc']
    scr='\n'.join(font+p+keys+['RUN','5','@esc','@esc','@esc','RUN','@esc','@esc']+typed+['@esc','@esc','NEW','PRINT 1234','@esc'])+'\n'
    try:
        try: r=subprocess.run([exe],input=scr.encode(),capture_output=True,timeout=4,env=env)
        except subprocess.TimeoutExpired: r=subprocess.run([exe],input=scr.encode(),capture_output=True,timeout=20,env=env)  # just slow?
        o=r.stdout.decode('latin1'); rc=r.returncode
    except subprocess.TimeoutExpired: o,rc='',-99
    bad='HANG' if rc==-99 else 'FLOOD' if rc==4 else f'CRASH{rc}' if rc else 'OOB' if '<OOB' in o else 'DEADPROMPT' if '1234\r' not in o.replace('\n','\r') else ''
    n+=1
    if bad:
        found.setdefault(bad,[]).append(scr)
        open(os.path.join(os.path.dirname(exe),f'fuzz_{bad}_{seed}.txt'),'w').write(min(found[bad],key=len))
print('seed',seed,'programs',n,{k:len(v) for k,v in found.items()})
sys.exit(1 if found else 0)
