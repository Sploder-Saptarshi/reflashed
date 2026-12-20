# vtmap.py <FP35 Mach-O> <FP35 symbols (nm -n)> <AIR vtables dir> <out.json>
# Virtual call slots, Flash Player 35 (arm64, 8-byte entries) -> AIR (armv7, 4-byte entries). FP35's vtables are
# plain pointers in the file (LC_DYLD_INFO rebases, no chained fixups), so each entry's function is the symbol at
# that address; AIR's come from its IR (@_ZTV... constants, one line each, from llvm-dis-14 of bc7/). Entries are
# matched by function name per class (primary vtable only: the first array of the constant / up to the next
# vtable symbol in FP35). out.json: { "_ZTV<class>": { fp35 byte offset in vtable: air byte offset } } where the
# offsets are as a virtual call uses them (from the address point, i.e. after offset-to-top and RTTI).
import json, os, re, struct, subprocess, sys, bisect

def macho_arm64(path):
    b = open(path, 'rb').read()
    if struct.unpack('>I', b[:4])[0] == 0xcafebabe:
        n = struct.unpack('>I', b[4:8])[0]
        for i in range(n):
            ct, cs, off, size, al = struct.unpack('>iiIII', b[8 + 20 * i:28 + 20 * i])
            if ct == 0x0100000c: return b[off:off + size]
    return b

def segments(m):
    ncmds = struct.unpack('<I', m[16:20])[0]; p = 32; segs = []
    for _ in range(ncmds):
        cmd, sz = struct.unpack('<II', m[p:p + 8])
        if cmd == 0x19:
            vmaddr, vmsize, fileoff, filesize = struct.unpack('<QQQQ', m[p + 24:p + 56])
            segs.append((vmaddr, vmsize, fileoff, filesize))
        p += sz
    return segs

def main():
    m = macho_arm64(sys.argv[1]); segs = segments(m)
    def read64(a):
        for va, vs, fo, fs in segs:
            if va <= a < va + fs: return struct.unpack('<Q', m[fo + a - va:fo + a - va + 8])[0]
        return None
    syms = []
    for l in open(sys.argv[2]):
        p = l.split()
        if len(p) >= 3: syms.append((int(p[0], 16), p[2][1:] if p[2].startswith('_') else p[2]))
    syms.sort(); addrs = [a for a, _ in syms]; at = {}
    for a, n in syms: at.setdefault(a, n)
    air = {}
    for f in os.listdir(sys.argv[3]):
        for l in open(os.path.join(sys.argv[3], f), encoding='latin-1'):
            n = l.split(' = ', 1)[0][1:].strip('"')
            if n in air: continue
            body = l.split(' = ', 1)[1]
            mm = re.search(r'\[\d+ x i8\*\] \[', body)   # first array value of the initializer
            if not mm: continue
            k = mm.end() - 1
            d = 0; ents = []; cur = ''
            for ch in body[k + 1:]:
                if ch in '([{': d += 1
                elif ch in ')]}':
                    if d == 0: break
                    d -= 1
                if ch == ',' and d == 0: ents.append(cur); cur = ''
                else: cur += ch
            ents.append(cur)
            names = []
            for e in ents:
                mm = re.search(r'@"?([\w$.]+)"?', e)
                names.append(mm.group(1) if mm and not mm.group(1).startswith('_ZTI') else None)
            air[n] = names[2:]   # after offset-to-top and RTTI
    out = {}; stats = [0, 0]
    byname = {n: a for a, n in syms}
    for n, an in air.items():
        a = byname.get(n)
        if a is None: continue
        i = bisect.bisect_right(addrs, a); end = addrs[i] if i < len(addrs) else a + 8 * 4096
        fp = []
        for off in range(16, min(end - a, 8 * 4096), 8):
            v = read64(a + off)
            fp.append(at.get(v) if v else None)
        pos = {}
        for j, f in enumerate(an):
            if f: pos.setdefault(f, j)
        mp = {}
        for k, f in enumerate(fp):
            if f and f in pos: mp[str(8 * k)] = 4 * pos[f]
        stats[0] += 1; stats[1] += len(mp)
        if mp: out[n] = mp
    json.dump(out, open(sys.argv[4], 'w'))
    print('vtables in both %d, slots mapped %d' % (stats[0], stats[1]))

main()
