import sys, collections
from elftools.elf.elffile import ELFFile
import capstone
path = sys.argv[1]
f = open(path,'rb'); elf = ELFFile(f)
t = elf.get_section_by_name('.text')
data = t.data(); base = t['sh_addr']
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32); md.detail=False
cnt = collections.Counter(); n=0; bad=0; off=0
while off < len(data):
    got=False
    for i in md.disasm(data[off:off+4096], base+off):
        cnt[i.mnemonic]+=1; n+=1; off=i.address-base+i.size; got=True
    if not got: bad+=1; off+=1
    elif off>=len(data): break
print("insns",n,"undecodable bytes",bad)
for m,c in cnt.most_common(60): print(m,c)
print("distinct mnemonics",len(cnt))
