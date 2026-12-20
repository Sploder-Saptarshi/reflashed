import json,sys,re,collections
J=json.load(open(sys.argv[1])); mods=J['mods']; dem=J['dem']
def ns(s):
    x=dem[s]
    x=re.sub(r'^(vtable for |typeinfo for |typeinfo name for |guard variable for |non-virtual thunk to |construction vtable for )','',x)
    m=re.match(r'([A-Za-z_][A-Za-z0-9_]*)::',x)
    return m.group(1) if m else ('C:'+x.split('(')[0] if '(' in x else 'G')
for m in sorted(mods):
    c=collections.Counter(ns(s) for s in mods[m]['D'])
    tot=sum(c.values())
    vm=c['avmplus']+c['MMgc']+c['avmshell']
    print(f"{m:40s} {tot:5d} vm={vm/tot if tot else 0:.2f} top={c.most_common(3)}")
