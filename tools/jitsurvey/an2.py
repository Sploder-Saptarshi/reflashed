import glob,re,collections
from capstone import *
from capstone.x86 import *
md=Cs(CS_ARCH_X86,CS_MODE_32); md.detail=True
last={}
for f in sorted(glob.glob('d/*.bin')):
    m=re.match(r'd/(\w+?)_(\d+)_([0-9a-f]+)_',f); last[(m.group(1),m.group(3))]=f
mn=collections.Counter(); am=collections.Counter(); fn=0; ninst=0; sizes=[]; calltgt=collections.Counter(); jtype=collections.Counter(); spec=collections.Counter(); flags=collections.Counter(); modrm=collections.Counter(); segs=0
for (tag,base),f in sorted(last.items()):
    b=open(f,'rb').read(); B=int(base,16)
    for m in re.finditer(rb'\x55\x8b\xec',b):
        i=m.start(); st=i; cnt=0; depth=0; ok=True
        while i<len(b):
            ins=next(md.disasm(b[i:i+15],B+i),None)
            if not ins: ok=False;break
            cnt+=1; mn[ins.mnemonic]+=1; i+=ins.size
            if ins.mnemonic=='ret': break
            if ins.mnemonic=='int3' or cnt>3000: ok=False;break
            for o in ins.operands:
                if o.type==X86_OP_MEM:
                    mm=o.mem; bn=ins.reg_name(mm.base) if mm.base else ''
                    k=('abs' if not mm.base and not mm.index else (bn+('+idx*%d'%mm.scale if mm.index else '')+('+d' if mm.disp else '')))
                    am[k]+=1
                    if mm.segment: spec['seg']+=1
            if ins.mnemonic=='call': calltgt['rel32' if ins.op_str.startswith('0x') else 'ind:'+ins.op_str.split('[')[0].strip()[:5]]+=1
            if ins.mnemonic in('jo','jno','jp','jnp','jc','jnc','jb','jae','js','jns','jl','jge','jle','jg','je','jne','jbe','ja','jmp'): jtype[ins.mnemonic]+=1
            if ins.mnemonic in('setl','setg','sete','setne','setb','seta','setae','setbe','setle','setge','cmovne','cmove','cmovl','cmovg','adc','sbb','lahf','sahf','fnstsw','ucomisd','comisd','pushf','popf','cld','std'): flags[ins.mnemonic]+=1
        if ok: fn+=1; ninst+=cnt; sizes.append(i-st)
print('functions',fn,'insts',ninst,'avg bytes',sum(sizes)/max(1,len(sizes)),'max',max(sizes))
print('MN',mn.most_common(60)); print('MEM',am.most_common(20)); print('CALL',calltgt); print('JCC',jtype.most_common()); print('FLAGS',flags); print(spec)
