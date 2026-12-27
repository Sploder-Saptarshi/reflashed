# keyboard_events.py <CTPlayer.bc> <out.ll>: keyboard input for the AIR player in the browser.
# AIR for iOS has no hardware-keyboard path; CTPlayer::PostKeyboardEvent(FlashKey*) (left from the desktop player)
# enters the player and sends one key as down, press and up together. This takes a copy of it,
# reflashed_key_event(player, key, mode), where mode bit 1 keeps the down and press and bit 2 the up, so a key can be
# held, and adds reflashed_key(code, special, mode), which builds the FlashKey for the running player (AIRRuntime +52).
# FlashKey(code, special, ...): special=1 -> code is a key id (13 Enter, 1/14/2/15 arrows, ...; see
# src/player/host/page/input.ts), special=0 -> code is the character.
# Mode bits 8, 16 and 32: Shift, Control and Alt are held. Bits 6-7: where the key is (KeyboardEvent.keyLocation:
# 0 standard, 1 left, 2 right, 3 numeric keypad); bits 8-15: its key code when the page knows it (the layout's own,
# as on Windows), 0 to have FlashKey::KeyCode work it out from the character. Bit 16: text without a key (no keyDown),
# bit 17: a key without text (a dead key).
# Mode bit 4 runs reflashed_entered_cb(view, arg, 0) (native/platform/page/player_view.c) in place of the key, with the
# player entered (GC, AvmCore, CorePlayer): the way in for calls from the page, such as ExternalInterface callbacks.
import re
import subprocess
import sys
import tempfile

src, out = sys.argv[1:3]
F = '_ZN8CTPlayer17PostKeyboardEventEP8FlashKey'
td = tempfile.mkdtemp()
subprocess.run(['llvm-extract-18', '--func=' + F, src, '-o', td + '/k.bc'], check=True)
ll = subprocess.run(
    ['llvm-dis-18', td + '/k.bc', '-o', '-'], capture_output=True, text=True, check=True
).stdout

m = re.search(r'^define ([^@]*)@' + F + r'\(ptr ([^%]*)%0, ptr %1\)([^{]*)\{\n', ll, re.M)
assert m, 'PostKeyboardEvent not found'
head = (
    'define void @reflashed_key_event(ptr %0, ptr %1, i32 %air.mode)' + m.group(3) + '{\n'
    '  %air.m1 = and i32 %air.mode, 1\n  %air.dn = icmp ne i32 %air.m1, 0\n'
    '  %air.m2 = and i32 %air.mode, 2\n  %air.up = icmp ne i32 %air.m2, 0\n'
    '  %air.m4 = and i32 %air.mode, 4\n  %air.cb = icmp ne i32 %air.m4, 0\n'
    '  %air.m16 = and i32 %air.mode, 65537\n  %air.kdn = icmp eq i32 %air.m16, 1\n'
    '  %air.m17 = and i32 %air.mode, 131073\n  %air.hdn = icmp eq i32 %air.m17, 1\n'
)
ll = ll[: m.start()] + head + ll[m.end() :]
n = 0


def sub(pat, repl_fn):
    global ll, n
    mm = re.search(pat, ll, re.M)
    assert mm, 'pattern not found: ' + pat
    ll = ll[: mm.start()] + repl_fn(mm) + ll[mm.end() :]
    n += 1


# View::KeyDown (vtable slot 4) and View::HandleKeyPress: only with bit 1; View::KeyUp (slot 3): only with bit 2
sub(
    r'^(\s+)(%\d+) = invoke zeroext i1 (%\d+)\((ptr [^,]*), (ptr [^,]*dereferenceable\(24\) %1), ptr null\)',
    lambda g: (
        f'{g[1]}%air.kd0 = select i1 %air.kdn, ptr {g[3]}, ptr @reflashed_key_nop3\n{g[1]}%air.kd = select i1 %air.cb, ptr @reflashed_entered_cb, ptr %air.kd0\n{g[1]}{g[2]} = invoke zeroext i1 %air.kd({g[4]}, {g[5]}, ptr null)'
    ),
)
sub(
    r'^(\s+)(%\d+) = invoke zeroext i1 @_ZN10coreplayer4View14HandleKeyPressERK8FlashKeybPi\(',
    lambda g: (
        f'{g[1]}%air.hp = select i1 %air.hdn, ptr @_ZN10coreplayer4View14HandleKeyPressERK8FlashKeybPi, ptr @reflashed_key_nop4\n{g[1]}{g[2]} = invoke zeroext i1 %air.hp('
    ),
)
sub(
    r'^(\s+)(%\d+) = invoke zeroext i1 (%\d+)\((ptr nonnull %\d+), (ptr nonnull dereferenceable\(24\) %1)\)',
    lambda g: (
        f'{g[1]}%air.ku = select i1 %air.up, ptr {g[3]}, ptr @reflashed_key_nop2\n{g[1]}{g[2]} = invoke zeroext i1 %air.ku({g[4]}, {g[5]})'
    ),
)
ll += """
define internal zeroext i1 @reflashed_key_nop2(ptr %0, ptr %1) { ret i1 false }
define internal zeroext i1 @reflashed_key_nop3(ptr %0, ptr %1, ptr %2) { ret i1 false }
define internal zeroext i1 @reflashed_key_nop4(ptr %0, ptr %1, i1 zeroext %2, ptr %3) { ret i1 false }
declare ptr @_ZN7runtime10AIRRuntime10getRuntimeEv()
declare zeroext i1 @reflashed_entered_cb(ptr, ptr, ptr)
declare ptr @_ZN8FlashKeyC2Eibbbbbbbbi(ptr, i32, i1 zeroext, i1 zeroext, i1 zeroext, i1 zeroext, i1 zeroext, i1 zeroext, i1 zeroext, i1 zeroext, i32)
define void @reflashed_key(i32 %code, i32 %special, i32 %mode) {
  %k = alloca [24 x i8], align 4
  %rt = call ptr @_ZN7runtime10AIRRuntime10getRuntimeEv()
  %pp = getelementptr inbounds i8, ptr %rt, i32 52
  %p = load ptr, ptr %pp, align 4
  %z = icmp eq ptr %p, null
  br i1 %z, label %done, label %go
go:
  %sp = icmp ne i32 %special, 0
  %bshift = and i32 %mode, 8
  %shift = icmp ne i32 %bshift, 0
  %bctrl = and i32 %mode, 16
  %ctrl = icmp ne i32 %bctrl, 0
  %balt = and i32 %mode, 32
  %alt = icmp ne i32 %balt, 0
  %loc6 = lshr i32 %mode, 6
  %loc = and i32 %loc6, 3
  %pad = icmp eq i32 %loc, 3
  %r = call ptr @_ZN8FlashKeyC2Eibbbbbbbbi(ptr %k, i32 %code, i1 zeroext %sp, i1 zeroext %shift, i1 zeroext %ctrl, i1 zeroext %alt, i1 zeroext false, i1 zeroext %pad, i1 zeroext false, i1 zeroext false, i32 %loc)
  %vk8 = lshr i32 %mode, 8
  %vk = and i32 %vk8, 255
  %hasvk = icmp ne i32 %vk, 0
  %vkv = select i1 %hasvk, i32 %vk, i32 -1
  %vkp = getelementptr inbounds i8, ptr %k, i32 4
  store i32 %vkv, ptr %vkp, align 4
  call void @reflashed_key_event(ptr %p, ptr %k, i32 %mode)
  br label %done
done:
  ret void
}
"""
open(out, 'w').write(ll)
print(f'keyboard_events: {n} calls guarded', file=sys.stderr)
