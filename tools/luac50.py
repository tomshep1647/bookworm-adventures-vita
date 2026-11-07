import struct,sys
OPS=["MOVE","LOADK","LOADBOOL","LOADNIL","GETUPVAL","GETGLOBAL","GETTABLE","SETGLOBAL","SETUPVAL","SETTABLE","NEWTABLE","SELF","ADD","SUB","MUL","DIV","POW","UNM","NOT","CONCAT","JMP","EQ","LT","LE","TEST","CALL","TAILCALL","RETURN","FORLOOP","TFORLOOP","TFORPREP","SETLIST","SETLISTO","CLOSE","CLOSURE"]
class R:
    def __init__(s,d): s.d=d; s.p=0
    def b(s): v=s.d[s.p]; s.p+=1; return v
    def i(s): v=struct.unpack_from('<i',s.d,s.p)[0]; s.p+=4; return v
    def u(s): v=struct.unpack_from('<I',s.d,s.p)[0]; s.p+=4; return v
    def n(s): v=struct.unpack_from('<d',s.d,s.p)[0]; s.p+=8; return v
    def s_(s):
        n=s.u()
        if n==0: return None
        v=s.d[s.p:s.p+n-1].decode('latin1'); s.p+=n; return v
def func(r):
    f={}
    f['src']=r.s_(); f['line']=r.i(); f['last']=r.i(); f['nups']=r.b(); f['np']=r.b(); f['va']=r.b(); f['ms']=r.b()
    n=r.i(); f['lines']=[r.i() for _ in range(n)]
    n=r.i(); f['locs']=[(r.s_(),r.i(),r.i()) for _ in range(n)]
    n=r.i(); f['upn']=[r.s_() for _ in range(n)]
    n=r.i(); k=[]
    for _ in range(n):
        t=r.b()
        if t==5: k.append(r.s_())
        elif t==3: k.append(r.n())
        elif t==4: k.append(r.i())
        elif t==0: k.append(None)
        elif t==1: k.append(bool(r.b()))
        else: raise Exception('const type %d at %d'%(t,r.p))
    f['k']=k
    n=r.i(); f['protos']=[func(r) for _ in range(n)]
    n=r.i(); f['code']=[r.u() for _ in range(n)]
    return f
def load(path):
    d=open(path,'rb').read(); r=R(d)
    assert d[:4]==b'\x1bLua'; r.p=4
    hdr=[r.b() for _ in range(11)]
    tn=r.n()
    f=func(r)
    return f,hdr,tn,r.p==len(d)
def dec(ins):
    op=ins&0x3f; a=(ins>>6)&0xff; c=(ins>>14)&0x1ff; b=(ins>>23)&0x1ff; bx=(ins>>14)&0x3ffff
    return op,a,b,c,bx,bx-131071
def dump(f,ind=0):
    p=' '*ind
    print(p+'function',f['src'],'line',f['line'],'nups',f['nups'],'params',f['np'],'stack',f['ms'],'code',len(f['code']))
    for pc,ins in enumerate(f['code']):
        op,a,b,c,bx,sbx=dec(ins)
        nm=OPS[op] if op<len(OPS) else '??%d'%op
        extra=''
        if nm in('LOADK',) and bx<len(f['k']): extra=repr(f['k'][bx])
        if nm in('GETGLOBAL','SETGLOBAL') and bx<len(f['k']): extra=repr(f['k'][bx])
        print(p,'%4d %-9s A=%d B=%d C=%d Bx=%d sBx=%d %s'%(pc,nm,a,b,c,bx,sbx,extra))
    for q in f['protos']: dump(q,ind+2)
if __name__=='__main__':
    f,h,tn,ok=load(sys.argv[1]); print(h,tn,'consumed_all=',ok); dump(f)
