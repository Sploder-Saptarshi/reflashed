# split_interpreter.py <in.ll> <out.ll>: split AIR's AVM2 interpreter so methods without exception handlers
# run a copy that never calls setjmp. wasm's setjmp lowering (one try region around the whole dispatch
# loop) made every bytecode 3-4x slower; only methods with handlers need it.
#   interpBoxed(env,argc,ap)      -> new wrapper: env->method->abc_exceptions (MethodInfo+40) ? _eh : _fast
#   interpBoxed_eh                -> the original
#   interpBoxed_fast              -> clone whose "has handlers" branch always skips the TRY
# Run simplifycfg afterwards so the clone's now-unreachable setjmp block is deleted before llc.
import re
import sys

src = open(sys.argv[1]).read()
NAME = '_ZN7avmplus11interpBoxedEPNS_9MethodEnvEiPi'
m = re.search(r'^define [^\n]*@' + NAME + r'\(ptr %0, i32 %1, ptr %2\)[^\n]*\{\n.*?^\}\n', src, re.M | re.S)
assert m, 'interpBoxed not found'
fn = m.group(0)
lines = fn.split('\n')
sj = [i for i, l in enumerate(lines) if re.search(r'call i32 @setjmp\(', l)]
assert len(sj) == 1, sj
i = sj[0]
while not re.match(r'^\d+:', lines[i]):
    i -= 1
blk = lines[i].split(':')[0]
j = i - 1
while not lines[j].strip():
    j -= 1
br = re.match(r'^(\s+)br i1 (%\w+), label (%\w+), label %' + blk + r'$', lines[j])
assert br, lines[j]
# the condition must be "exceptions pointer == null" loaded from MethodInfo+40
fast = lines[:]
fast[j] = '%sbr label %s   ; split_interpreter: never set up the TRY' % (br.group(1), br.group(3))
k = j
while not re.match(r'^\d+:', fast[k]):
    k -= 1
pred = fast[k].split(':')[0]
# drop the removed edge from the setjmp block's phis
k = i + 1
while fast[k].lstrip().startswith('%') and ' = phi ' in fast[k]:
    fast[k] = re.sub(r',\s*\[ [^\]]*, %' + pred + r' \]', '', fast[k])
    fast[k] = re.sub(r'\[ [^\]]*, %' + pred + r' \],\s*', '', fast[k])
    k += 1
fast = '\n'.join(fast).replace('@' + NAME + '(', '@' + NAME + '_fast(', 1)
eh = fn.replace('@' + NAME + '(', '@' + NAME + '_eh(', 1)
fast = re.sub(r'^define (?!internal)', 'define internal ', fast, count=1)
eh = re.sub(r'^define (?!internal)', 'define internal ', eh, count=1)
wrap = """define i32 @%s(ptr %%0, i32 %%1, ptr %%2) {
  %%m.p = getelementptr inbounds i8, ptr %%0, i32 8
  %%m = load ptr, ptr %%m.p, align 4
  %%x.p = getelementptr inbounds i8, ptr %%m, i32 40
  %%x = load ptr, ptr %%x.p, align 4
  %%none = icmp eq ptr %%x, null
  br i1 %%none, label %%fast, label %%eh
fast:
  %%r1 = tail call i32 @%s_fast(ptr %%0, i32 %%1, ptr %%2)
  ret i32 %%r1
eh:
  %%r2 = tail call i32 @%s_eh(ptr %%0, i32 %%1, ptr %%2)
  ret i32 %%r2
}
""" % (NAME, NAME, NAME)
open(sys.argv[2], 'w').write(src[: m.start()] + wrap + '\n' + eh + '\n' + fast + src[m.end() :])
print('split_interpreter: setjmp block %%%s, branch line %d' % (blk, j))
