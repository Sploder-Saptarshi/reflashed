# fieldsdump.py <air-fields.txt> <cc.sh> [flags...]: compare avmplus source layouts with AIR's air-fields file
import re,subprocess,sys,collections
AF=sys.argv[1]; CC=sys.argv[2]; FL=sys.argv[3:]+['-Xclang','-fno-access-control']
structs={}; cur=None
for l in open(AF):
    p=l.split()
    if l.startswith('struct '):
        name=p[2]
        cur=name; structs[cur]={'size':int(p[1]),'fields':{}}
    elif l.startswith('field ') and cur:
        structs[cur]['fields'][p[-1]]=int(p[1])
names=[n for n in structs if re.match(r'^(avmplus|MMgc)::',n)]
def tu(ns): return '#include "avmplus.h"\n'+''.join('int s%d=sizeof(%s);\n'%(i,n) for i,n in enumerate(ns))
ok=list(names)
for it in range(6):
    open('/tmp/lay/f.cpp','w').write(tu(ok))
    r=subprocess.run([CC,'/tmp/lay/f.cpp']+FL+['-ferror-limit=0'],capture_output=True,text=True)
    bad=set(int(m) for m in re.findall(r'f\.cpp:(\d+):\d+: error',r.stderr))
    if not bad: break
    ok=[n for i,n in enumerate(ok) if i+2 not in bad]
r=subprocess.run([CC,'/tmp/lay/f.cpp']+FL+['-Xclang','-fdump-record-layouts'],capture_output=True,text=True)
lay={}; cur=None
for l in r.stdout.split('\n'):
    m=re.match(r'\s+0 \| (?:class|struct|union) (\S.*)$',l)
    if m and cur is None: cur=m.group(1); lay[cur]={'fields':{}}; continue
    m2=re.match(r'\s+(\d+) \|   (?! )(?:.*?)(\w+)$',l)
    if cur and m2 and '(base)' not in l and 'vtable pointer' not in l: lay[cur]['fields'].setdefault(m2.group(2),int(m2.group(1)))
    m3=re.search(r'\[sizeof=(\d+)',l)
    if m3 and cur: lay[cur]['size']=int(m3.group(1)); cur=None
same=diff=fs=fd=0; out=[]
for n in ok:
    if n not in lay: continue
    a=structs[n]; b=lay[n]
    sz=(a['size']==b.get('size'))
    af={f:v for f,v in a['fields'].items() if not f.isdigit()}; fdiff=[(f,af[f],b['fields'].get(f)) for f in af if b['fields'].get(f)!=af[f]]
    fs+=len(af)-len(fdiff); fd+=len(fdiff)
    if sz and not fdiff: same+=1
    else: diff+=1; out.append((n,a['size'],b.get('size'),fdiff))
print('air-fields VM structs',len(names),'resolved in avmplus',len(ok),'compared',same+diff)
print('identical',same,'different',diff,'| listed fields same',fs,'different',fd)
for o in sorted(out,key=lambda x:x[0])[:int(__import__('os').environ.get('SHOW','40'))]: print('  ',o)
