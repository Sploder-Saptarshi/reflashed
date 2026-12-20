# abcasm.py: tiny ABC (AVM2 bytecode) assembler for VM smoke tests and benchmarks without an AS3 compiler.
# A program is Python: build methods with Asm(), then Abc.write(path). Only what the tests need.
import struct
def u30(v):
    out=b''
    while True:
        b=v&0x7f; v>>=7
        if v: out+=bytes([b|0x80])
        else: return out+bytes([b])
def s24(v): return struct.pack('<i',v)[:3]
OP={'getlocal0':0xd0,'getlocal1':0xd1,'getlocal2':0xd2,'getlocal3':0xd3,'setlocal1':0xd5,'setlocal2':0xd6,'setlocal3':0xd7,
    'pushscope':0x30,'popscope':0x1d,'returnvalue':0x48,'returnvoid':0x47,'add':0xa0,'add_i':0xc5,'subtract':0xa1,'subtract_i':0xc6,
    'multiply':0xa2,'multiply_i':0xc7,'divide':0xa3,'modulo':0xa4,'convert_i':0x73,'convert_d':0x75,'coerce_a':0x82,'dup':0x2a,'pop':0x29,
    'swap':0x2b,'label':0x09,'increment_i':0xc0,'decrement_i':0xc1,'pushnull':0x20,'pushundefined':0x21,'pushtrue':0x26,'pushfalse':0x27,
    'getglobalscope':0x64,'bitand':0xa8,'bitor':0xa9,'bitxor':0xaa,'lshift':0xa5,'rshift':0xa6,'urshift':0xa7,'nop':0x02,
    'newactivation':0x57,'getlocal':0x62,'setlocal':0x63,'pushbyte':0x24,'pushshort':0x25,'pushint':0x2d,'pushdouble':0x2f,'pushstring':0x2c,
    'inclocal_i':0xc2,'declocal_i':0xc3,'getlex':0x60,'getproperty':0x66,'setproperty':0x61,'initproperty':0x68,'findpropstrict':0x5d,
    'callproperty':0x46,'callpropvoid':0x4f,'constructprop':0x4a,'newarray':0x56,'newobject':0x55,'getslot':0x6c,'setslot':0x6d,
    'newfunction':0x40,'call':0x41,'kill':0x08,'jump':0x10,'iflt':0x15,'ifle':0x16,'ifgt':0x17,'ifge':0x18,'ifeq':0x13,'ifne':0x14,
    'iftrue':0x11,'iffalse':0x12,'ifstricteq':0x19,'ifstrictne':0x1a,'ifnlt':0x0c,'getlocal_n':0x62,'lessthan':0xad,'equals':0xab,'length':0}
BR={'jump','iflt','ifle','ifgt','ifge','ifeq','ifne','iftrue','iffalse','ifstricteq','ifstrictne','ifnlt'}
OP['throw']=0x03
class Abc:
    def __init__(s): s.ints=[];s.doubles=[];s.strings=[];s.nss=[];s.mns=[];s.methods=[];s.bodies=[];s.scripts=[]
    def string(s,v):
        if v not in s.strings: s.strings.append(v)
        return s.strings.index(v)+1
    def int_(s,v):
        if v not in s.ints: s.ints.append(v)
        return s.ints.index(v)+1
    def double(s,v):
        if v not in s.doubles: s.doubles.append(v)
        return s.doubles.index(v)+1
    def ns(s,name,kind=0x16):  # PackageNamespace
        k=(kind,s.string(name))
        if k not in s.nss: s.nss.append(k)
        return s.nss.index(k)+1
    def qname(s,name,ns='',kind=0x16):
        k=(0x07,s.ns(ns,kind),s.string(name))
        if k not in s.mns: s.mns.append(k)
        return s.mns.index(k)+1
    def method(s,code,nparams=0,max_stack=8,locals_=8,scope=(0,2),traits=(),exceptions=(),ptypes=None,rtype=0):
        s.methods.append((nparams,rtype,list(ptypes) if ptypes else [0]*nparams)); idx=len(s.methods)-1
        s.bodies.append((idx,max_stack,locals_,scope,code,exceptions)); return idx
    def write(s,path):
        b=struct.pack('<HH',16,46)
        b+=u30(len(s.ints)+1 if s.ints else 0)+b''.join(u30(v&0xffffffff) if v>=0 else u30(v&0xffffffff) for v in s.ints)
        b+=u30(0)  # uints
        b+=u30(len(s.doubles)+1 if s.doubles else 0)+b''.join(struct.pack('<d',v) for v in s.doubles)
        b+=u30(len(s.strings)+1 if s.strings else 0)+b''.join(u30(len(x.encode()))+x.encode() for x in s.strings)
        b+=u30(len(s.nss)+1 if s.nss else 0)+b''.join(bytes([k])+u30(n) for k,n in s.nss)
        b+=u30(0)  # ns sets
        b+=u30(len(s.mns)+1 if s.mns else 0)+b''.join(bytes([k])+u30(a)+u30(c) for k,a,c in s.mns)
        b+=u30(len(s.methods))
        for n,rt,pt in s.methods: b+=u30(n)+u30(rt)+b''.join(u30(t) for t in pt)+u30(0)+bytes([0])
        b+=u30(0)  # metadata
        b+=u30(0)  # classes
        b+=u30(len(s.scripts))
        for init,traits in s.scripts:
            b+=u30(init)+u30(len(traits))
            for name,slot in traits: b+=u30(name)+bytes([0])+u30(slot)+u30(0)+u30(0)  # slot trait, type *, no value
        b+=u30(len(s.bodies))
        for idx,ms,lc,(isd,msd),code,exc in s.bodies:
            b+=u30(idx)+u30(ms)+u30(lc)+u30(isd)+u30(msd)+u30(len(code))+code+u30(len(exc))
            for fr,to,tg in exc: b+=u30(fr)+u30(to)+u30(tg)+u30(0)+u30(0)
            b+=u30(0)
        open(path,'wb').write(b)
class Asm:
    def __init__(s,abc): s.abc=abc; s.ins=[]; s.labels={}
    def L(s,name): s.labels[name]=len(s.ins); s.ins.append(('L',name)); return s
    def __getattr__(s,op):
        def f(*args): s.ins.append((op,args)); return s
        return f
    def code(s):
        # two passes: sizes then offsets
        def enc(op,args,pos,addr):
            if op=='L': return b''
            if op in BR:
                tgt=addr[args[0]]; return bytes([OP[op]])+s24(tgt-(pos+4))
            o=bytes([OP[op]])
            if op=='pushbyte': return o+bytes([args[0]&0xff])
            if op=='pushshort': return o+u30(args[0]&0x3fffffff)
            if op=='pushint': return o+u30(s.abc.int_(args[0]))
            if op=='pushdouble': return o+u30(s.abc.double(args[0]))
            if op=='pushstring': return o+u30(s.abc.string(args[0]))
            if op in ('getlocal','setlocal','inclocal_i','declocal_i','kill','getslot','setslot','newarray','newobject','newfunction','call'): return o+u30(args[0])
            if op in ('getlex','getproperty','setproperty','initproperty','findpropstrict'): return o+u30(args[0])
            if op in ('callproperty','callpropvoid','constructprop'): return o+u30(args[0])+u30(args[1])
            return o
        addr={}; pos=0
        for op,args in s.ins:
            if op=='L': addr[args]=pos; continue
            pos+=len(enc(op,args,pos,{k:0 for k in s.labels} if op in BR else addr)) if op not in BR else 4
        s.addr=addr
        out=b''; pos=0
        for op,args in s.ins:
            if op=='L': continue
            e=enc(op,args,pos,addr); out+=e; pos+=len(e)
        return out
