# a64cmp.py <AIR arm64 module .s (llc-18 output)> <FP35 arm64 disassembly (llvm-objdump -d --no-show-raw-insn)> [--show N]: for each function defined in both,
# compare the immediate offsets of loads and stores off non-stack base registers (field accesses) in AIR's arm64
# build (compiled here from its bitcode) and in Flash Player 35's arm64 slice. Equal offset sets mean the structs
# those functions touch have the same arm64 layout in both, so AIR's arm64 -> armv7 map applies to FP35 code.
import re, subprocess, sys, collections

MEM = re.compile(r'\b(ldr\w*|str\w*|ldp\w*|stp\w*|ldur\w*|stur\w*)\s+([^\[]*)\[(\w+)(?:,\s*#(-?(?:0x)?[0-9a-fA-F]+))?\]')

def offsets(lines):
    c = collections.Counter()
    for l in lines:
        m = MEM.search(l)
        if not m: continue
        base = m.group(3)
        if base in ('sp', 'x29', 'fp'): continue
        off = m.group(4)
        c[int(off, 0) if off else 0] += 1
    return c

def air_funcs(path):
    funcs = {}; cur = None
    for l in open(path):
        m = re.match(r'^(__Z\w+):', l)
        if m: cur = m.group(1)[1:]; funcs[cur] = []; continue
        if cur and ('.cfi_endproc' in l): cur = None; continue
        if cur: funcs[cur].append(l)
    return funcs

def fp_funcs(dis, names):
    want = set(names); out = {}; cur = None
    for l in open(dis):
        if l.endswith(':\n') and not l.startswith(' ') and not l[0].isdigit():
            n = l[:-2]; n = n[1:] if n.startswith('_') else n
            cur = n if n in want else None
            if cur: out[cur] = []
            continue
        if cur: out[cur].append(l)
    return out

def main():
    air = air_funcs(sys.argv[1])
    names = sorted(air)
    fp = fp_funcs(sys.argv[2], names)
    same = diff = 0; rows = []
    for n in names:
        if n not in fp: continue
        a, f = offsets(air[n]), offsets(fp[n])
        sa, sf = set(a), set(f)
        if not sa and not sf: continue
        j = len(sa & sf) / len(sa | sf)
        rows.append((j, n, sorted(sa - sf), sorted(sf - sa)))
        if sa == sf: same += 1
        else: diff += 1
    rows.sort()
    show = int(sys.argv[sys.argv.index('--show') + 1]) if '--show' in sys.argv else 15
    for j, n, oa, of in rows[:show]:
        print('%.2f %s\n   only AIR: %s\n   only FP35: %s' % (j, n[:110], [hex(x) for x in oa[:12]], [hex(x) for x in of[:12]]))
    print('functions compared %d: same offset sets %d, different %d, mean similarity %.2f' % (len(rows), same, diff, sum(r[0] for r in rows) / max(len(rows), 1)))

main()
