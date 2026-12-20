# boundary.py <dir with syms.json, ir/>: VM / GLUE / RT cross-reference counts
import json,os,re,sys,collections
W=sys.argv[1]
J=json.load(open(W+'/syms.json')); mods=J['mods']; dem=J['dem']
VMX={'AvmBridge','AvmPlusScriptableObject','CTAIRIsolate','CTClipboard','CTIsolate','CTWindowCapabilities','DragManager',
 'FlashRuntimeIsolate','NumberFormatterWorker','PlayerAvmCore','PlayerAvmDebugger','PlayerAvmErrors','PlayerToplevel',
 'cameraglue','microphoneglue','netParser','netstreamglue','DomainMgr','GlobalizationUtils','ObjectIO','DataIO','Coder','AvmSerializer'}
def nsfrac(m):
    D=mods[m]['D']
    if not D: return 0
    return sum(1 for s in D if re.match(r'(vtable for |typeinfo (name )?for )?(avmplus|MMgc)::',dem[s]))/len(D)
cls={}
for m in mods:
    f=nsfrac(m)
    if f>=0.5 and 'Glue' not in m and m not in VMX: cls[m]='VM'
    elif f>=0.5: cls[m]='GLUE'
    else: cls[m]='RT'
owner={}
for m in mods:
    for s in mods[m]['D']: owner[s[1:]]=m
weak=set(s[1:] for m in mods for s in mods[m]['W'])
# VM-owned classes: classes with a strong member defined in a VM module
vmcls=set()
for s,m in owner.items():
    if cls[m]!='VM': continue
    d=dem.get('_'+s,'')
    mm=re.match(r'((?:avmplus|MMgc)::[A-Za-z0-9_]+)::',d)
    if mm: vmcls.add(mm.group(1))
calls=collections.Counter(); dist=collections.defaultdict(set); ind=collections.Counter(); gep=collections.Counter(); gepmods=collections.Counter()
for m in mods:
    p=W+'/ir/'+m+'.json'
    if not os.path.exists(p): continue
    d=json.load(open(p)); a=cls[m]; ind[a]+=d['ind']
    for t,n in d['calls'].items():
        if t in owner:
            b=cls[owner[t]]
            if a!=b: calls[(a,b)]+=n; dist[(a,b)].add(t)
        elif t in weak: calls[(a,'inline')]+=n
        else: calls[(a,'ext')]+=n
    if a!='VM':
        k=0
        for t,n in d['geps'].items():
            mm=re.match(r'%"class\.((?:avmplus|MMgc)::[A-Za-z0-9_]+)"',t)
            if mm and mm.group(1) in vmcls: gep[(a,mm.group(1))]+=n; k+=n
        if k: gepmods[a]+=1
print('modules',collections.Counter(cls.values()))
print('VM classes',len(vmcls))
for k in sorted(calls): print('calls',k,calls[k],'distinct',len(dist.get(k,())))
print('indirect calls',dict(ind))
for a in ('GLUE','RT'):
    tot=sum(n for (x,_),n in gep.items() if x==a)
    print('inline VM-layout GEPs from',a,tot,'in',gepmods[a],'modules; top',[ (c,n) for (x,c),n in gep.most_common() if x==a][:12])
json.dump({'cls':cls},open(W+'/cls.json','w'))
