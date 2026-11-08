"""pamrender.py - scratch-quality PAM compositor used as EVIDENCE for docs/pam.md (Checkpoint 3), not a player.
Draws a timeline frame of a .pam from build/extracted (parts via jpg + `_` mask, ascending id, nearest sampling), and fits it
against the owner's reference/native/menu.png. Needs ffmpeg + ffprobe for image decoding (PC only; never part of the Vita build).
Usage: pamrender.py [frame]  -> build/pamrender_frame.png and the fit line. Outputs go to build/ (git-ignored)."""
import sys,os,subprocess,math,zlib,struct,glob
sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__))))
import pam
R='build/extracted/images/pam/images/'
def dec(path,pix):
    p=subprocess.run(['ffprobe','-v','error','-select_streams','v:0','-show_entries','stream=width,height','-of','csv=p=0',path],capture_output=True,text=True).stdout.strip().split(',')
    w,h=int(p[0]),int(p[1])
    raw=subprocess.run(['ffmpeg','-v','error','-i',path,'-f','rawvideo','-pix_fmt',pix,'-'],capture_output=True).stdout
    return w,h,raw
_idx=None
def find(base):
    """case-insensitive lookup of base.{jpg,gif,png} in the part image folder (the pak's names are mixed case)"""
    global _idx
    if _idx is None: _idx={os.path.basename(f).lower():f for f in glob.glob(R+'*')}
    for e in ('.jpg','.gif','.png'):
        f=_idx.get((base+e).lower())
        if f: return f
cache={}
def image(name):
    b=name.replace('(add)','').lower()
    if b in cache: return cache[b]
    c=find(b); m=find(b+'_')
    w,h,raw=dec(c,'rgba'); px=bytearray(raw)
    if m:
        mw,mh,mr=dec(m,'gray')
        if (mw,mh)==(w,h):
            for i in range(w*h): px[i*4+3]=mr[i]
    elif c.endswith('.jpg'): pass
    cache[b]=(w,h,px); return cache[b]
def mul(A,B): # apply B first then A ; matrices (a,b,c,d,tx,ty): x'=a x+c y+tx, y'=b x+d y+ty
    a,b,c,d,tx,ty=A; e,f,g,h,ux,uy=B
    return (a*e+c*f, b*e+d*f, a*g+c*h, b*g+d*h, a*ux+c*uy+tx, b*ux+d*uy+ty)
def rotm(r,x,y): return (math.cos(r),math.sin(r),-math.sin(r),math.cos(r),x,y)
def state_at(tl,k):
    live={}
    for i in range(k+1):
        fr=tl[i]
        for r in fr.get('remove',[]): live.pop(r,None)
        for a in fr.get('append',[]): live[a['id']]=dict(a=a,start=i,m=rotm(0,0,0),col=None)
        for c in fr.get('change',[]):
            o=live[c['id']]; o['m']=rotm(c.get('rot',0),c['x'],c['y']); 
            if 'color' in c: o['col']=c['color']
    return live
def draw(h,tl,k,M,canvas,W,H,pc=(255,255,255,255)):
    live=state_at(tl,k)
    for id in sorted(live):
        o=live[id]; a=o['a']; MM=mul(M,o['m'])
        col=tuple(pc[i]*(o['col'][i] if o['col'] else 255)//255 for i in range(4))   # colour is inherited down the sprite chain; RGB tints the texel, A scales alpha (same rule as src/anim/pam.c)
        if a['sprite']:
            sp=h['sprites'][a['res']]
            draw(h,sp,(k-o['start'])%len(sp),MM,canvas,W,H,col)
        else:
            name=h['parts'][a['res']][0]; w,hh,px=image(name)
            r,x,y=pam.image_transform(h['parts'][a['res']][1])
            T=mul(MM,rotm(r,x,y))
            det=T[0]*T[3]-T[1]*T[2]
            if abs(det)<1e-9: continue
            # bbox
            xs=[];ys=[]
            for cx,cy in((0,0),(w,0),(0,hh),(w,hh)):
                xs.append(T[0]*cx+T[2]*cy+T[4]); ys.append(T[1]*cx+T[3]*cy+T[5])
            for Y in range(max(0,int(min(ys))),min(H,int(max(ys))+2)):
                for X in range(max(0,int(min(xs))),min(W,int(max(xs))+2)):
                    dx=X+.5-T[4]; dy=Y+.5-T[5]
                    u=( T[3]*dx-T[2]*dy)/det; v=(-T[1]*dx+T[0]*dy)/det
                    iu=int(math.floor(u)); iv=int(math.floor(v))
                    if 0<=iu<w and 0<=iv<hh:
                        q=(iv*w+iu)*4; al=px[q+3]
                        if al==0: continue
                        al=al*col[3]//255
                        rgb=[px[q+i]*col[i]//255 for i in range(3)]
                        if name.startswith('(add)'):
                            p=canvas[Y*W+X]; canvas[Y*W+X]=tuple(min(255,p[i]+rgb[i]*al//255) for i in range(3))+(255,)
                        elif al==255 or canvas[Y*W+X][3]==0:
                            canvas[Y*W+X]=(rgb[0],rgb[1],rgb[2],al)
                        else:
                            p=canvas[Y*W+X]; canvas[Y*W+X]=tuple((rgb[i]*al+p[i]*(255-al))//255 for i in range(3))+(max(al,p[3]),)
def png(path,W,H,canvas):
    raw=b''.join(b'\0'+bytes(v for p in canvas[y*W:(y+1)*W] for v in p) for y in range(H))
    def ch(t,d): return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    open(path,'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',W,H,8,6,0,0,0))+ch(b'IDAT',zlib.compress(raw))+ch(b'IEND',b''))

def fit_mmlex(frame=0, ref_path='reference/native/menu.png', window=((290-20, 290+20), (269-20, 269+20))):
    """draw mmlex main timeline `frame`; best integer origin on the 800x600 screenshot over the opaque green body pixels above the
    book (y<130 in the animation). -> (mean |diff| summed over R,G,B, ox, oy, pixel count)"""
    h = pam.parse(open('build/extracted/images/pam/mmlex.pam', 'rb').read()); W, H = h['w'] // 20, h['h'] // 20
    ref = dec(ref_path, 'rgba')[2]
    cv = [(0, 0, 0, 0)] * (W * H)
    draw(h, h['main'], frame, (1, 0, 0, 1, 0, 0), cv, W, H)
    png('build/pamrender_frame%d.png' % frame, W, H, cv)
    pts = [(i % W, i // W, p) for i, p in enumerate(cv) if p[3] == 255 and i // W < 130 and p[1] > p[0] + 40][::3]
    best = (1e18, 0, 0, len(pts))
    for oy in range(window[1][0], window[1][1] + 1):
        for ox in range(window[0][0], window[0][1] + 1):
            s = 0
            for x, y, p in pts:
                q = ((y + oy) * 800 + x + ox) * 4
                s += abs(p[0] - ref[q]) + abs(p[1] - ref[q + 1]) + abs(p[2] - ref[q + 2])
            s /= len(pts)
            if s < best[0]: best = (s, ox, oy, len(pts))
    return best

if __name__ == '__main__':
    f = int(sys.argv[1]) if len(sys.argv) > 1 else 0
    print('frame %d: mean abs diff %.2f at origin (%d,%d), %d green px sampled' % ((f,) + fit_mmlex(f)))
