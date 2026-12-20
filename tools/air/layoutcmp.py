# layoutcmp.py <hmasm dir> <x86 objdump> : per-function field-offset sets, armv7 (iOS) vs x86 (Android)
import re,os,sys,collections,json
arm={}
for f in os.listdir(sys.argv[1]):
    if not f.endswith('.s'): continue
    cur=None
    for l in open(os.path.join(sys.argv[1],f)):
        m=re.match(r'^(__Z\S+):',l)
        if m: cur=m.group(1)[1:]; arm.setdefault(cur,set()); continue
        if cur and l.startswith('\t'):
            for r,o in re.findall(r'\[(r\d+|lr|r12), #(\d+)\]',l):
                if r!='r7' and int(o)>=4 and int(o)<4096: arm[cur].add(int(o))
x86={}; cur=None
for l in open(sys.argv[2]):
    m=re.match(r'^[0-9a-f]+ <(_Z[^@>]+)(@@Base)?>:',l)
    if m: cur=m.group(1); x86.setdefault(cur,set()); continue
    if cur:
        for r,o in re.findall(r'\[(e[a-d]x|e[sd]i)\+0x([0-9a-f]+)\]',l):
            v=int(o,16)
            if 4<=v<4096: x86[cur].add(v)
common=[f for f in arm if f in x86 and len(arm[f])>=3 and len(x86[f])>=3]
res={}
for f in common:
    a,b=arm[f],x86[f]; res[f]=(len(a&b)/len(a|b),sorted(a-b),sorted(b-a))
json.dump(res,open('/tmp/layoutcmp.json','w'))
v=[r[0] for r in res.values()]
print('functions compared',len(v),'mean jaccard %.2f'%(sum(v)/len(v)))
for t in (0.9,0.7,0.5,0.3): print(' >=%.1f'%t, sum(1 for x in v if x>=t))
