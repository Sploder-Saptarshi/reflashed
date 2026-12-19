# print the T.hx swatch rows (fail codes row 1, debug values row 2) from a native corpus dump: python3 -I tools/natvals.py name
import sys
d=open('/tmp/nc_%s.ppm'%sys.argv[1],'rb').read(); p=d.split(b'\n',3); w,h=map(int,p[1].split()); px=p[3]
def at(x,y): o=(y*w+x)*3; return (px[o]<<16)|(px[o+1]<<8)|px[o+2]
cen=at(w//2,h//2); print("centre %06x"%cen)
for row,y in (('fails',5),('vals',17)):
    v=[]
    for i in range(30):
        c=at(i*10+5,y)
        if c==cen: break
        v.append(c)
    print(row, ['%x'%c for c in v], v)
    if row=='vals': print('txt', ''.join(chr(b) if 32<=b<127 else '.' for c in v for b in (c>>16,(c>>8)&255,c&255)))
