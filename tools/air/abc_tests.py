# abc_tests.py <outdir>: writes the smoke and benchmark ABC files used by airwasm/run.mjs
import sys,os
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from abcasm import Abc,Asm
out=sys.argv[1]; os.makedirs(out,exist_ok=True)
def script(name,build):
    a=Abc(); m=Asm(a); build(a,m); idx=a.method(m.code(),max_stack=10,locals_=10,scope=(0,2)); a.scripts.append((idx,[])); a.write(os.path.join(out,name)); print(name)
# 1+2 -> 3
script('t_add.abc',lambda a,m: m.getlocal0().pushscope().pushbyte(1).pushbyte(2).add().returnvalue())
# integer loop: sum of i for i < N (int locals)
def intloop(N):
    def b(a,m):
        m.getlocal0().pushscope().pushbyte(0).setlocal1().pushbyte(0).setlocal2().jump('c')
        m.L('b').label().getlocal1().getlocal2().add_i().setlocal1().inclocal_i(2)
        m.L('c').getlocal2().pushint(N).iflt('b').getlocal1().returnvalue()
    return b
script('t_loop.abc',intloop(1000))
script('b_intloop.abc',intloop(30000000))
# Number loop: x = x*1.000001 + 0.5, 10M iterations
def numloop(N):
    def b(a,m):
        m.getlocal0().pushscope().pushdouble(1.0).setlocal1().pushbyte(0).setlocal2().jump('c')
        m.L('b').label().getlocal1().pushdouble(1.000001).multiply().pushdouble(0.5).add().setlocal1().inclocal_i(2)
        m.L('c').getlocal2().pushint(N).iflt('b').getlocal1().returnvalue()
    return b
script('b_numloop.abc',numloop(10000000))
# string concat + Array push via builtins: a=[]; for i<N: a.push(i); return a.length
def arrloop(N):
    def b(a,m):
        push=a.qname('push','http://adobe.com/AS3/2006/builtin',0x08); length=a.qname('length')
        m.getlocal0().pushscope().newarray(0).setlocal1().pushbyte(0).setlocal2().jump('c')
        m.L('b').label().getlocal1().getlocal2().callpropvoid(push,1).inclocal_i(2)
        m.L('c').getlocal2().pushint(N).iflt('b').getlocal1().getproperty(length).returnvalue()
    return b
script('b_array.abc',arrloop(2000000))

# exceptions: try { throw "boom" } catch (e) { return e + "!" }  -> "boom!"
a=Abc(); m=Asm(a)
m.getlocal0().pushscope().L('from').pushstring('boom').throw().L('to').L('tgt').getlocal0().pushscope().pushstring('!').add().returnvalue()
code=m.code(); ad=m.addr
idx=a.method(code,max_stack=10,locals_=10,scope=(0,2),exceptions=[(ad['from'],ad['to'],ad['tgt'])]); a.scripts.append((idx,[])); a.write(os.path.join(out,'t_exc.abc')); print('t_exc.abc')
# uncaught: throw 42 -> host reports error: 42
script('t_throw.abc',lambda a,m: m.getlocal0().pushscope().pushbyte(42).throw())
