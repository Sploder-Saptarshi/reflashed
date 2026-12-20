# jitset.py: x86 functions absent from the iOS HMAOT build, their size, and what they call
import re,bisect,collections,sys
fn={}
for l in open('/tmp/x86dem.txt'):
    p=l.rstrip('\n').split(' ',3)
    if len(p)==4 and p[2] in 'TtWw':
        a=int(p[0],16); s=int(p[1],16)
        if s and a not in fn: fn[a]=(s,p[3])
addrs=sorted(fn)
hm=set(x.rstrip('\n') for x in open(sys.argv[1]))
def base(n): return n.split('(')[0]
def owner(a):
    i=bisect.bisect_right(addrs,a)-1
    if i<0: return None
    b=addrs[i]; return b if a<b+fn[b][0] else None
jit={a for a in addrs if base(fn[a][1]) not in hm}
calls=collections.Counter(); dist=collections.defaultdict(set)
for l in open('/tmp/x86calls.txt'):
    m=re.match(r'\s*([0-9a-f]+):\s+call\s+([0-9a-f]+)\b',l)
    if not m: continue
    s=owner(int(m.group(1),16)); t=owner(int(m.group(2),16))
    if s is None or t is None: continue
    if s in jit and t not in jit: calls['jit->vm']+=1; dist['jit->vm'].add(t)
    if s not in jit and t in jit: calls['vm->jit']+=1; dist['vm->jit'].add(t)
grp=collections.Counter()
for a in jit:
    n=fn[a][1]; k=re.match(r'(?:non-virtual thunk to )?([A-Za-z_0-9]+(?:::[A-Za-z_0-9]+)?)',n)
    grp[k.group(1) if k else n]+=fn[a][0]
print('x86 functions',len(addrs),'bytes',sum(fn[a][0] for a in addrs))
print('absent from HMAOT',len(jit),'bytes',sum(fn[a][0] for a in jit))
for k,v in grp.most_common(40): print(f'  {v:8d} {k}')
for k in calls: print(k,calls[k],'distinct',len(dist[k]))
print('vm->jit targets',sorted(base(fn[t][1]) for t in dist['vm->jit'])[:80])
