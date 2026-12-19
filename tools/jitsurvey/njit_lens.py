# compare web/jit.js linear decode (tools/jitsurvey/njit_test.js out.json) with capstone: python3 -I njit_lens.py <dumpdir> lens.json
import sys,json
from capstone import *
md=Cs(CS_ARCH_X86,CS_MODE_32)
d=sys.argv[1]; L=json.load(open(sys.argv[2])); bad=0; n=0
for fn in L:
    b=open(d+'/'+fn['f'],'rb').read(); BASE=0x200000
    for off,ln,mn in fn['l']:
        o=off; ins=next(md.disasm(b[o:o+15],o),None); n+=1
        if ln==0:
            print('UNSUP',fn['f'],hex(o),mn,b[o:o+8].hex(),ins and (ins.mnemonic,ins.op_str)); bad+=1
        elif not ins or ins.size!=ln:
            print('LEN',fn['f'],hex(o),mn,ln,ins and (ins.size,ins.mnemonic,ins.op_str)); bad+=1
print(n,'insns',bad,'mismatch')
