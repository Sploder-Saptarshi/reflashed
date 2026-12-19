import re,sys,os
# usage: parse.py log tag  -> writes <tag>_<n>_<base>.bin + .meta
log,tag=sys.argv[1:3]; d=os.path.dirname(os.path.abspath(log))
cur=None; out=[]
def flush():
    if cur: 
        b=cur['buf']; open(f"{d}/{tag}_{len(out)}_{cur['base']:08x}.bin",'wb').write(bytes(b)); open(f"{d}/{tag}_{len(out)}_{cur['base']:08x}.meta",'w').write(f"base=0x{cur['base']:x} len=0x{len(b):x} miss=0x{cur['miss']:x} ret=0x{cur['ret']:x} eax=0x{cur['eax']:x}\n"); out.append(cur)
h=lambda s:int(s,16)
for l in open(log,errors='replace'):
    m=re.search(r'JDHDR base=(\w+) len=(\w+) miss=(\w+) ret=(\w+) eax=(\w+)',l)
    if m:
        flush(); b,n,mi,r,e=map(h,m.groups()); cur=dict(base=b,miss=mi,ret=r,eax=e,buf=bytearray(n)); continue
    m=re.search(r'JD (\w{8}) (\w{8}) ([0-9a-f]+)\s*$',l)
    if m and cur:
        off=h(m.group(2)); x=bytes.fromhex(m.group(3)); cur['buf'][off:off+len(x)]=x
flush(); print(len(out),'dumps')
