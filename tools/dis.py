import sys
import os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from luac50 import load
N={0:'MOVE',1:'LOADK',2:'LOADBOOL',3:'LOADNIL',4:'GETUPVAL',5:'GETGLOBAL',6:'GETTABLE',7:'SETGLOBAL',8:'SETUPVAL',9:'SETTABLE',10:'NEWTABLE',11:'SELF',12:'ADD',13:'SUB',14:'MUL',15:'DIV',16:'POW?',17:'MOD?',18:'UNM?',19:'u19',20:'NOT?',21:'CONCAT',22:'JMP',23:'EQ',24:'LT',25:'LE',26:'TEST',27:'CALL',28:'TAILCALL',29:'RETURN',30:'FORLOOP',31:'TFORLOOP',32:'TFORPREP',33:'SETLIST',34:'SETLISTO',35:'CLOSE',36:'GETTABLE_K',37:'GETGLOBAL4?',38:'op38?',39:'SETGLOBAL',40:'SETTABLE_K',41:'SETMEMBER',42:'GETMEMBER',43:'SELF_R0',44:'CALL_S',45:'TAILCALL_S',46:'INTCAST?',47:'op47?',48:'CLOSURE'}
def D(ins):
    return ins&63,(ins>>24)&0xff,(ins>>15)&0x1ff,(ins>>6)&0x1ff,(ins>>6)&0x3ffff
def rk(f,x):
    if x>=250 and False: pass
    return x
def dump(f,ind=0):
    p=' '*ind
    print(p+'-- function %s params=%d stack=%d nk=%d'%(f['src'],f['np'],f['ms'],len(f['k'])))
    print(p+'-- K:',f['k'])
    for pc,ins in enumerate(f['code']):
        op,a,b,c,bx=D(ins)
        nm=N.get(op,'OP%d'%op)
        x=''
        if bx<len(f['k']) and op in(1,5,7,37,39,41,42): x='; K[%d]=%r'%(bx,f['k'][bx])
        print(p,'%3d %-9s A=%-3d B=%-3d C=%-3d Bx=%-6d%s'%(pc,nm,a,b,c,bx,x))
    for q in f['protos']: dump(q,ind+4)
if __name__=='__main__': dump(load(sys.argv[1])[0])
