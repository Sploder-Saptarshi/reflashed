# irshow.py <ir-ll-dir> <class>: top-level fields of an IR struct with armv7 offsets
import sys,os
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from irlayout import IRTypes
T=IRTypes()
for f in os.listdir(sys.argv[1]): T.load(open(os.path.join(sys.argv[1],f)).read())
for c in sys.argv[2:]:
    key=next(k for k in ('%%"class.%s"'%c,'%%"struct.%s"'%c,'%%class.%s'%c,'%%struct.%s'%c) if k in T.defs)
    p=T.parse(T.defs[key]); off=0
    print(c,'size',T.sa(key)[0])
    for f in p[2]:
        sz,al=T.sa(f)
        if not p[1]: off=(off+al-1)//al*al
        print('  %4d %4d %s'%(off,sz,f[:110])); off+=sz
