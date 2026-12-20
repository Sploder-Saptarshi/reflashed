# Session 57: # summarise pphost PROF samples by lifted function (nearest f_ entry at or below): python3 -I natprof.py samples.txt funcs.txt [N]
import sys, bisect, collections
fs = sorted(int(l.strip()[2:], 16) for l in open(sys.argv[2]))
c = collections.Counter(); n = 0
for l in open(sys.argv[1]):
    l = l.strip(); n += 1
    if l.startswith('x '): c[l] += 1; continue
    a = int(l, 16); i = bisect.bisect_right(fs, a) - 1; c['f_%08x' % fs[i] if i >= 0 else '?'] += 1
print('samples', n)
for k, v in c.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 30): print('%6d %5.1f%%  %s' % (v, 100 * v / n, k))
