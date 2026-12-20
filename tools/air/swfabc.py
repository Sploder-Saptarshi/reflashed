# swfabc.py <in.swf> <out.abc>: writes the ABC of the SWF's (first) DoABC tag (for SWFs we built, e.g. with Haxe)
import struct,sys,zlib
d=open(sys.argv[1],'rb').read()
if d[:3]==b'CWS': d=d[:8]+zlib.decompress(d[8:])
elif d[:3]!=b'FWS': sys.exit('not an uncompressed/zlib SWF')
nbits=d[8]>>3; p=8+((5+4*nbits+7)//8)+4
while p<len(d):
    h=struct.unpack_from('<H',d,p)[0]; p+=2; code=h>>6; ln=h&63
    if ln==63: ln=struct.unpack_from('<I',d,p)[0]; p+=4
    if code==82:   # DoABC: flags, name, abc
        q=p+4; q=d.index(b'\0',q)+1; open(sys.argv[2],'wb').write(d[q:p+ln]); print(sys.argv[2], p+ln-q, 'bytes'); break
    if code==72: open(sys.argv[2],'wb').write(d[p:p+ln]); print(sys.argv[2], ln, 'bytes'); break
    p+=ln
