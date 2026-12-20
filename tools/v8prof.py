# V8 tick profile with wasm function names (works under JSPI, unlike the CDP profiler): run pptest with
#   JSFLAGS="--prof --logfile=/tmp/v8.log --no-logfile-per-isolate --perf-basic-prof" (writes /tmp/v8.log + /tmp/perf-PID.map), then
#   python3 -I tools/v8prof.py /tmp/v8.log /tmp/perf-PID.map [from_s] [top_n]
# Self time per code object (renderer main thread, 1 ms ticks); JIT translations show as wasm-function[N]-N-liftoff/turbofan.
import sys,bisect,re,collections
mp=sys.argv[2]; ents={}
for l in open(mp):
    p=l.rstrip('\n').split(' ',2)
    if len(p)<3: continue
    a=int(p[0],16); ents[a]=(int(p[1],16),p[2])
ks=sorted(ents)
ticks=[]
for l in open(sys.argv[1]):
    if l.startswith('tick,'):
        f=l.split(',');ticks.append((int(f[1],16),int(f[2])))
t0=float(sys.argv[3]) if len(sys.argv)>3 else 0
c=collections.Counter(); n=0
for pc,t in ticks:
    if t/1000.0<t0: continue
    n+=1
    i=bisect.bisect_right(ks,pc)-1
    nm='?'
    if i>=0:
        a=ks[i]; sz,name=ents[a]
        if pc<a+sz: nm=name
    c[nm]+=1
cls=collections.Counter()
for nm,v in c.items():
    k='other'
    if re.search(r'f_[0-9a-f]{8}',nm): k='lifted'
    elif 'call_ind' in nm: k='call_ind'
    elif 'jit_call' in nm or 'jit_lookup' in nm: k='jit_call'
    elif re.search(r'wasm-function|^Function:f-|^Wasm:f-|\bf-', nm) or nm.startswith('Function:f '): k='jit?'
    elif nm=='?': k='unknown'
    elif 'Builtin' in nm: k='builtin'
    elif nm.startswith('JS:') or 'LazyCompile' in nm: k='js'
    cls[k]+=v
print('ticks',n, dict(cls.most_common()))
for nm,v in c.most_common(int(sys.argv[4]) if len(sys.argv)>4 else 40): print(v, nm[:110])
