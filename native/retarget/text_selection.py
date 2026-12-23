# text_selection.py <edittext.ll> <out.ll>: text selection and the caret in text fields.
# AIR for iOS leaves both to the native UITextField it puts over a focused field, so its RichEdit::Draw has neither.
# This calls native/platform/script/text_fields.c from RichEdit::Draw where the desktop player draws them: reflashed_text_line before a
# line's text (the selection's background), reflashed_text_out in place of the text runs' EDevice::TextOut (selected
# characters are white) and reflashed_text_caret after the line's text. Also sends RichEdit::HandleKeyPress through
# reflashed_text_key (Windows key bindings).
import re
import sys

src, out = sys.argv[1:3]
ll = open(src).read()
m = re.search(r'^define void @_ZN8RichEdit4DrawEPK11DisplayTool.*?^}\n', ll, re.M | re.S)
assert m, 'RichEdit::Draw not found'
f = m[0]


def one(pat, s, what):
    r = re.findall(pat, s, re.M)
    assert len(r) >= 1, 'text_selection: not found: ' + what
    return re.search(pat, s, re.M)


# the loop over the lines: CalcLineMetrics(this, line, &metrics) in the block that starts with y's and line's phis
c = one(
    r'^  (?:tail )?call void @_ZN8RichEdit15CalcLineMetricsEiP12ELineMetrics\(ptr [^%]*%0, i32 (%\d+), ptr [^%]*(%\d+)\).*\n',
    f,
    'CalcLineMetrics',
)
line, met = c[1], c[2]
blk = f.rfind('\n\n', 0, c.start())
phis = re.findall(r'^  (%\d+) = phi i32 ', f[blk : c.start()], re.M)
ys = [
    p for p in phis if re.search(r'^  %\d+ = add nsw i32 %\d+, ' + re.escape(p) + r'\n  %\d+ = load', f, re.M)
]
assert line in phis and len(ys) == 1, 'text_selection: line loop'
y = ys[0]
# the runs: TextOut with the run's first column from CalcXPos(this, line, column)
t = one(
    r'^(  )(?:tail )?call void @(_ZN7EDevice7TextOutEffP5ECharS1_i4SRGBPN7saffron16SSaffronRendererEP6RColor)\((ptr .*)\)(.*)$',
    f,
    'TextOut',
)
cols = re.findall(
    r'call double @_ZN8RichEdit8CalcXPosEiiPibS0_\(ptr [^%]*%0, i32 '
    + re.escape(line)
    + r', i32 (%\d+), ptr null, i1 zeroext false, ptr null\)',
    f[: t.start()],
)
assert cols, 'text_selection: run column'
f = (
    f[: t.start()]
    + f'  call void @reflashed_text_out({t[3]}, ptr %0, i32 {line}, i32 {cols[-1]}){t[4]}'
    + f[t.end() :]
)
# before the runs: the test for an empty line after the clip tests (numchars without the newline > 0)
n = one(r'^  (%\d+) = phi i32 \[ 0, %\d+ \], \[ %\d+, %\d+ \]\n', f[c.end() :], 'line length')
e = one(r'^  %\d+ = icmp sgt i32 ' + n[1] + r', 0\n', f, 'empty line test')
f = (
    f[: e.start()]
    + f'  call void @reflashed_text_line(ptr %0, i32 {line}, i32 {y}, ptr {met})\n'
    + f[e.start() :]
)
# after the runs: the next line's y
nx = one(
    r'^  (%\d+) = add nsw i32 (%\d+), '
    + re.escape(y)
    + r'\n  %\d+ = load i32, ptr %\d+, align 4[^\n]*\n  %\d+ = icmp sgt i32 \1, ',
    f[e.end() :],
    'end of line',
)
p = e.end() + nx.start()
f = f[:p] + f'  call void @reflashed_text_caret(ptr %0, i32 {line}, i32 {y}, ptr {met})\n' + f[p:]
ll = ll[: m.start()] + f + ll[m.end() :]
ll, k = re.subn(
    r'^(define [^@]*@)_ZN8RichEdit14HandleKeyPressERK8FlashKey\(', r'\1air_orig_RichEditKey(', ll, flags=re.M
)
assert k == 1, 'text_selection: HandleKeyPress'
ll += """
declare void @reflashed_text_line(ptr, i32, i32, ptr)
declare void @reflashed_text_out(ptr, float, float, ptr, ptr, i32, [1 x i32], ptr, ptr, ptr, i32, i32)
declare void @reflashed_text_caret(ptr, i32, i32, ptr)
"""
if re.search(r'call .*@_ZN8RichEdit14HandleKeyPressERK8FlashKey\(', ll):
    ll += 'declare zeroext i1 @_ZN8RichEdit14HandleKeyPressERK8FlashKey(ptr, ptr)\n'
open(out, 'w').write(ll)
print(f'text_selection: line {line} y {y} metrics {met} column {cols[-1]}')
