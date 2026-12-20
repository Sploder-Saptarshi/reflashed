# abcrebase.py <in.abc> <out.abc> <pkg.Class|pkg.*>...: point every multiname that names one of these classes at
# Object instead, so ABC built for the player (Haxe's flash.Boot extends MovieClip) loads in the bare VM.
import struct,sys
d=bytearray(open(sys.argv[1],'rb').read()); out=sys.argv[2]; targets=[t.rsplit('.',1) for t in sys.argv[3:]]
p=4
def u30():
    global p; r=0; s=0
    while True:
        b=d[p]; p+=1; r|=(b&0x7f)<<s; s+=7
        if not b&0x80: return r
def enc(v):
    o=b''
    while True:
        b=v&0x7f; v>>=7
        if v: o+=bytes([b|0x80])
        else: return o+bytes([b])
n=u30(); [u30() for _ in range(max(n-1,0))]
n=u30(); [u30() for _ in range(max(n-1,0))]
n=u30(); p+=8*max(n-1,0)
n=u30(); strs=['']
for _ in range(max(n-1,0)):
    l=u30(); strs.append(d[p:p+l].decode('utf8','replace')); p+=l
n=u30(); nss=[None]
for _ in range(max(n-1,0)):
    k=d[p]; p+=1; nss.append((k,u30()))
n=u30()
for _ in range(max(n-1,0)):
    c=u30(); [u30() for _ in range(c)]
pub=[i for i,x in enumerate(nss) if x and x[0]==0x16 and strs[x[1]]=='']
obj=strs.index('Object') if 'Object' in strs else None
if not pub or obj is None: sys.exit('no public namespace or "Object" string to point at')
n=u30(); edits=[]
for _ in range(max(n-1,0)):
    k=d[p]; p+=1
    if k in (0x07,0x0D):
        s=p; ns=u30(); nm=u30()
        if nss[ns] and ([strs[nss[ns][1]],strs[nm]] in targets or any(t[1]=='*' and strs[nss[ns][1]].startswith(t[0]+'.') and nss[ns][0]==0x16 and strs[nm][:1].isupper() for t in targets)): edits.append((s,p))
    elif k in (0x0F,0x10): u30()
    elif k in (0x11,0x12): pass
    elif k in (0x09,0x0E): u30(); u30()
    elif k in (0x1B,0x1C): u30()
    elif k==0x1D: u30(); c=u30(); [u30() for _ in range(c)]
for s,e in reversed(edits): d[s:e]=enc(pub[0])+enc(obj)
open(out,'wb').write(d); print(out,'rebased',len(edits),'multinames')
