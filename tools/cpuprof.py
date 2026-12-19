# summarise a Chromium .cpuprofile (CDP Profiler) by self time: python3 -I tools/cpuprof.py file.cpuprofile [N]
# produced by: GEN=/home/user/work/gen_pp WAIT=15000 PERF=20000 PROF=/tmp/x.cpuprofile node web/pptest.js perf.swf out.png  (gen_pp keeps the f_XXXXXXXX names = ELF addresses)
import json, collections, sys
p = json.load(open(sys.argv[1])); nodes = {n['id']: n for n in p['nodes']}; self_ = collections.Counter()
for sid, d in zip(p['samples'], p['timeDeltas']): self_[sid] += d
tot = sum(self_.values()); by = collections.Counter()
for sid, t in self_.items(): cf = nodes[sid]['callFrame']; by[cf['functionName'] or '(anon)'] += t
print('total ms', tot / 1000)
for k, v in by.most_common(int(sys.argv[2]) if len(sys.argv) > 2 else 25): print('%7.1f ms %5.1f%%  %s' % (v / 1000, 100 * v / tot, k))
