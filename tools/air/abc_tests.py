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

# functions (the JIT compiles functions; script init bodies run in the interpreter)
def fnscript(name,body_build,nparams,arg,ptypes=None,rtype=0,slot_fn=False):
    a=Abc(); f=Asm(a); body_build(a,f)
    fi=a.method(f.code(),nparams=nparams,max_stack=10,locals_=10,scope=(1,3),ptypes=ptypes,rtype=rtype)
    m=Asm(a); fn=a.qname('fn')
    m.getlocal0().pushscope().getglobalscope().newfunction(fi).setslot(1)
    m.getlex(fn).pushnull().pushint(arg).call(1).returnvalue()
    idx=a.method(m.code(),max_stack=10,locals_=10,scope=(0,2)); a.scripts.append((idx,[(fn,1)]))
    a.write(os.path.join(out,name)); print(name)
def sumloop(a,m):   # function(n:int):int { var s:int=0; for (var i:int=0;i<n;i++) s+=i; return s }
    m.getlocal0().pushscope().pushbyte(0).setlocal2().pushbyte(0).setlocal3().jump('c')
    m.L('b').label().getlocal2().getlocal3().add_i().setlocal2().inclocal_i(3)
    m.L('c').getlocal3().getlocal1().iflt('b').getlocal2().returnvalue()
def fib(a,m):       # function(n) { return n < 2 ? n : fn(n-1) + fn(n-2) }  (untyped, late-bound calls)
    fn=a.qname('fn')
    m.getlocal0().pushscope().getlocal1().pushbyte(2).iflt('base')
    m.getlex(fn).pushnull().getlocal1().pushbyte(1).subtract().call(1)
    m.getlex(fn).pushnull().getlocal1().pushbyte(2).subtract().call(1).add().returnvalue()
    m.L('base').getlocal1().returnvalue()
def numfn(a,m):     # function(n:int):Number { var x:Number=1; for (i<n) x = x*1.000001+0.5; return x }
    m.getlocal0().pushscope().pushdouble(1.0).setlocal2().pushbyte(0).setlocal3().jump('c')
    m.L('b').label().getlocal2().pushdouble(1.000001).multiply().pushdouble(0.5).add().setlocal2().inclocal_i(3)
    m.L('c').getlocal3().getlocal1().iflt('b').getlocal2().returnvalue()
def thrower(a,m):   # function(n) { try { throw n } catch (e) { return e + 1 } }
    m.getlocal0().pushscope().L('from').getlocal1().throw().L('to').L('tgt').getlocal0().pushscope().pushbyte(1).add().returnvalue()
INT=None

def typed(name,body,arg,num=False,exc=False):
    a=Abc(); f=Asm(a); body(a,f); tint=a.qname('int'); tnum=a.qname('Number')
    code=f.code(); excs=[(f.addr['from'],f.addr['to'],f.addr['tgt'])] if exc else ()
    fi=a.method(code,nparams=1,max_stack=10,locals_=10,scope=(1,3),ptypes=[0 if exc else tint],rtype=0 if exc else (tnum if num else tint),exceptions=excs)
    m=Asm(a); fn=a.qname('fn')
    m.getlocal0().pushscope().getglobalscope().newfunction(fi).setslot(1)
    m.getlex(fn).pushnull().pushint(arg).call(1).returnvalue()
    idx=a.method(m.code(),max_stack=10,locals_=10,scope=(0,2)); a.scripts.append((idx,[(fn,1)]))
    a.write(os.path.join(out,name)); print(name)
typed('t_fn.abc',sumloop,1000)            # 499500
typed('b_fnloop.abc',sumloop,30000000)    # 30M iterations, compare b_intloop
typed('b_fnnum.abc',numfn,10000000,num=True)
typed('t_fnexc.abc',thrower,41,exc=True)  # 42
fnscript('t_fib.abc',fib,1,20)            # 6765
fnscript('b_fib.abc',fib,1,27)            # 196418

# builtin library methods written in AS3 (run JIT-compiled with AIRJIT_ALL=1)
AS3NS='http://adobe.com/AS3/2006/builtin'
def builtins(a,m):
    B=lambda n: a.qname(n,AS3NS,0x08)
    m.getlocal0().pushscope()
    m.pushbyte(3).pushbyte(1).pushbyte(2).pushbyte(5).pushbyte(4).newarray(5).setlocal1()
    m.getlocal1().callpropvoid(B('sort'),0)                         # [1,2,3,4,5]
    m.getlocal1().callpropvoid(B('reverse'),0)                      # [5,4,3,2,1]
    m.getlocal1().pushstring('-').callproperty(B('join'),1).setlocal2()      # "5-4-3-2-1"
    m.getlocal2().pushstring('-').callproperty(B('split'),1).pushstring('+').callproperty(B('join'),1)  # "5+4+3+2+1"
    m.pushstring('|').add()
    m.getlocal1().pushbyte(2).callproperty(B('indexOf'),1).add()   # "...|3"
    m.pushstring('|').add()
    m.getlocal1().pushbyte(1).pushbyte(3).callproperty(B('slice'),2).pushstring(',').callproperty(B('join'),1).add()  # "|4,3"
    m.pushstring('|').add()
    m.pushstring('Hello World').pushstring('o').callproperty(B('lastIndexOf'),1).add()   # "|7"
    m.returnvalue()
script('t_builtins.abc',builtins)   # 5+4+3+2+1|3|4,3|7

# GC under load from JIT code: build a 300k-long chain of arrays held only by a local, then walk it
def gcchain(a,m):
    pop=a.qname('pop',AS3NS,0x08)
    m.getlocal0().pushscope().pushnull().setlocal2().pushbyte(0).setlocal3().jump('c1')
    m.L('b1').label().getlocal3().getlocal2().newarray(2).setlocal2().inclocal_i(3)
    m.L('c1').getlocal3().getlocal1().iflt('b1')
    m.pushbyte(0).setlocal(4).jump('c2')
    m.L('b2').label().getlocal2().callproperty(pop,0).setlocal(5).getlocal(4).getlocal2().callproperty(pop,0).add().setlocal(4).getlocal(5).setlocal2()
    m.L('c2').getlocal2().iftrue('b2').getlocal(4).returnvalue()
def untyped_fn(name,body,arg):
    a=Abc(); f=Asm(a); body(a,f); tint=a.qname('int')
    fi=a.method(f.code(),nparams=1,max_stack=10,locals_=10,scope=(1,3),ptypes=[tint])
    m=Asm(a); fn=a.qname(name.split('.')[0])
    m.getlocal0().pushscope().getglobalscope().newfunction(fi).setslot(1)
    m.getlex(fn).pushnull().pushint(arg).call(1).returnvalue()
    idx=a.method(m.code(),max_stack=10,locals_=10,scope=(0,2)); a.scripts.append((idx,[(fn,1)]))
    a.write(os.path.join(out,name)); print(name)
untyped_fn('t_gcchain.abc',gcchain,300000)   # 44999850000
untyped_fn('t_gcsmall.abc',gcchain,3000)     # 4498500 (for AIR_GC_MODE=2)
untyped_fn('b_gcchain.abc',gcchain,3000000)  # 4499998500000
