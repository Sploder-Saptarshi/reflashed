# modsyms.py <nmdir> <out.json>: per-module defined/undefined symbols with demangled names
import os,sys,json,subprocess
d=sys.argv[1]; mods={}
allsyms=set()
for f in sorted(os.listdir(d)):
    m=f[:-4]; D=[];W=[];U=[]
    for line in open(os.path.join(d,f)):
        p=line.split()
        if len(p)==2 and p[0]=='U': U.append(p[1])
        elif len(p)==3:
            t=p[1]; s=p[2]
            (W if t in 'WVwv' else D).append(s)
    mods[m]={'D':D,'W':W,'U':U}; allsyms.update(D+W+U)
names=sorted(allsyms)
inp='\n'.join(n[1:] if n.startswith('_') else n for n in names)
out=subprocess.run(['llvm-cxxfilt-18'],input=inp,capture_output=True,text=True).stdout.split('\n')
dem=dict(zip(names,out))
json.dump({'mods':mods,'dem':dem},open(sys.argv[2],'w'))
print(len(mods),len(names))
