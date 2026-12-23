#!/usr/bin/env python3
# Copies Flash Player 35's built-in AS2 setup SWF (the uncompressed FWS movie that CorePlayer::InitGlobalObject
# pushes into a ScriptPlayer to make Math, String, MovieClip, setInterval and the other AS2 globals) out of the
# FP35 Mach-O. AIR for iOS left it out (InitGlobalsWithoutScript); reflashed/plat/script/avm1.c plays it instead.
# The SWF is Adobe's data: it goes to the work directory, never into the repo.
#   python3 -I reflashed/fp35/global_movie.py <fp35 binary> <workdir>/fp35/global.swf
import struct
import sys

d = open(sys.argv[1], 'rb').read()
best = None
i = d.find(b'FWS')
while i >= 0:
    if i + 8 <= len(d):
        n = struct.unpack('<I', d[i + 4 : i + 8])[0]
        b = d[i : i + n]
        # the setup movie: one frame of DoAction calling ASnative to build the globals
        if (
            1000 < n < 1 << 20
            and len(b) == n
            and b.count(b'ASnative')
            and b.count(b'setInterval')
            and b.count(b'createEmptyMovieClip')
        ):
            if best:
                sys.exit('fp35global: more than one setup SWF')
            best = b
    i = d.find(b'FWS', i + 1)
if not best:
    sys.exit('fp35global: no setup SWF found')
open(sys.argv[2], 'wb').write(best)
print('fp35global: %d bytes, SWF version %d' % (len(best), best[3]))
