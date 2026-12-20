# wdis.py <jit.wasm> [offset]: disassemble a module made by wasmback.cpp (only the opcodes it emits);
# with an offset, show the instructions around it (offsets as V8 reports them: from the module start).
import sys
d=open(sys.argv[1],'rb').read(); at=int(sys.argv[2],0) if len(sys.argv)>2 else None
p=8
def u(): 
    global p; r=s=0
    while True:
        b=d[p]; p+=1; r|=(b&0x7f)<<s; s+=7
        if not b&0x80: return r
def sl():
    global p; r=s=0
    while True:
        b=d[p]; p+=1; r|=(b&0x7f)<<s; s+=7
        if not b&0x80:
            if b&0x40 and s<64: r-=1<<s
            return r
types=[]
NAMES={0x00:'unreachable',0x01:'nop',0x0b:'end',0x0f:'return',0x1a:'drop',0x1b:'select',0x45:'i32.eqz',0x46:'i32.eq',0x47:'i32.ne',
 0x48:'i32.lt_s',0x49:'i32.lt_u',0x4a:'i32.gt_s',0x4b:'i32.gt_u',0x4c:'i32.le_s',0x4d:'i32.le_u',0x4e:'i32.ge_s',0x4f:'i32.ge_u',0x52:'i64.ne',
 0x61:'f64.eq',0x63:'f64.lt',0x64:'f64.gt',0x65:'f64.le',0x66:'f64.ge',0x6a:'i32.add',0x6b:'i32.sub',0x6c:'i32.mul',0x71:'i32.and',0x72:'i32.or',
 0x73:'i32.xor',0x74:'i32.shl',0x75:'i32.shr_s',0x76:'i32.shr_u',0x7c:'i64.add',0x7d:'i64.sub',0x7e:'i64.mul',0x84:'i64.or',0x86:'i64.shl',0x88:'i64.shr_u',
 0x99:'f64.abs',0x9a:'f64.neg',0x9f:'f64.sqrt',0xa0:'f64.add',0xa1:'f64.sub',0xa2:'f64.mul',0xa3:'f64.div',0xa7:'i32.wrap',0xac:'i64.ext_s',0xad:'i64.ext_u',
 0xb6:'f32.demote',0xb7:'f64.cvt_s',0xb8:'f64.cvt_u',0xbb:'f64.promote',0xbd:'i64.reinterp',0xbf:'f64.reinterp'}
MEM={0x28:'i32.load',0x2a:'f32.load',0x2b:'f64.load',0x2c:'i32.load8_s',0x2d:'i32.load8_u',0x2e:'i32.load16_s',0x2f:'i32.load16_u',
 0x36:'i32.store',0x38:'f32.store',0x39:'f64.store',0x3a:'i32.store8',0x3b:'i32.store16'}
out=[]
while p<len(d):
    sid=d[p]; p+=1; ln=u(); end=p+ln
    if sid==1:
        for _ in range(u()):
            p+=1; a=[d[p+i] for i in range(u())]; p+=len(a)
            r=[d[p+i] for i in range(u())]; p+=len(r); types.append((a,r))
    if sid==10:
        u(); u(); 
        for _ in range(u()): u(); p+=1
        depth=0
        while p<end:
            o=p; op=d[p]; p+=1; t=''
            if op in (0x02,0x03,0x04,0x06): p+=1; t={2:'block',3:'loop',4:'if',6:'try'}[op]
            elif op==0x05: t='else'
            elif op in (0x07,): t='catch %d'%u()
            elif op==0x09: t='rethrow %d'%u()
            elif op in (0x0c,0x0d): t=('br %d' if op==0x0c else 'br_if %d')%u()
            elif op==0x0e: n=u(); l=[u() for _ in range(n)]; t='br_table %s default %d'%(l[:6],u())
            elif op==0x11: ty=u(); p+=1; t='call_indirect type %d %s'%(ty,types[ty])
            elif op in (0x20,0x21,0x22): t={0x20:'local.get',0x21:'local.set',0x22:'local.tee'}[op]+' %d'%u()
            elif op in (0x23,0x24): t=('global.get %d' if op==0x23 else 'global.set %d')%u()
            elif op==0x41: t='i32.const %d'%sl()
            elif op==0x42: t='i64.const %d'%sl()
            elif op==0x44: import struct; t='f64.const %r'%struct.unpack_from('<d',d,p)[0]; p+=8
            elif op in MEM: a=u(); off=u(); t='%s offset=%d'%(MEM[op],off)
            elif op==0xfc: t='0xfc %d'%u()
            elif op in NAMES: t=NAMES[op]
            else: t='?? 0x%02x'%op
            out.append((o,t))
    p=end
for i,(o,t) in enumerate(out):
    if at is None or abs(i-[k for k,(oo,_) in enumerate(out) if oo<=at][-1])<=12: print('%6x  %s%s'%(o,t,'   <====' if at is not None and o==max(x for x,_ in out if x<=at) else ''))
