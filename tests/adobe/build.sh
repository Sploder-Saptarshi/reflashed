#!/bin/bash
# Builds the movies in this directory from src/ (Haxe 4, Python 3). Their .txt files are what Adobe's 32-bit Windows debug projector traces.
cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -rf $T' EXIT
b() { cp src/$1.hx $T/Main.hx; haxe -cp $T -main Main -swf $2.swf -swf-version $3 -D swf-header=400:400:24:FFFFFF -D fdb; }
cp src/*.jpg $T
b offstage offstage9 9; b offstage offstage11 11; b offstage2 matrix9 9; b offstage2 matrix10 10
b stage3dsoft stage3dsoft 13; b recursion recursion 26; b maths maths 11; b dates dates 11; b colormatrix colormatrix 11; b bitmaps bitmaps 11; b as3child as3child 11; b jpegcolor jpegcolor 11; b convolve convolve 11; b stress stress 25; b endless endless 25
# as2loader.swf: trace("a"); loadMovieNum("as3child.swf", 0) as SWF 7
python3 - <<'P'
import struct
act = b'\x96\x03\x00\x00a\x00' + b'\x26'
u = b'as3child.swf\0_level0\0'; act += b'\x83' + struct.pack('<H', len(u)) + u + b'\0'
tag = lambda t, d: struct.pack('<HI', t << 6 | 63, len(d)) + d
body = bytes([0x70, 0, 0x0f, 0xa0, 0, 0, 0xfa, 0]) + struct.pack('<HH', 24 << 8, 1)
body += tag(9, b'\xff\xff\xff') + tag(12, act) + tag(1, b'') + tag(0, b'')
open('as2loader.swf', 'wb').write(b'FWS\x07' + struct.pack('<I', len(body) + 8) + body)
P
# as2stress/*.as: one frame script each, put into base.swf (an empty SWF 8) by FFDec (FFDEC=.../ffdec.jar)
if [ -n "$FFDEC" ]; then mkdir -p $T/imp/scripts/frame_1
  for f in as2stress/*.as; do cp $f $T/imp/scripts/frame_1/DoAction.as; java -jar "$FFDEC" -importScript as2stress/base.swf ${f%.as}.swf $T/imp > /dev/null; done; fi
