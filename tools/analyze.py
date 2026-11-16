import sys, collections
from elftools.elf.elffile import ELFFile
from capstone import *
f=open(sys.argv[1],'rb'); elf=ELFFile(f)
text=elf.get_section_by_name('.text'); base=text['sh_addr']; data=text.data()
syms=[s for s in elf.get_section_by_name('.symtab').iter_symbols() if s['st_info']['type']=='STT_FUNC' and s['st_value']>=base and s['st_value']<base+len(data)]
funcs=sorted({s['st_value']:(s.name,s['st_size']) for s in syms}.items())
print('funciones con símbolo:',len(funcs), 'bytes cubiertos:',sum(v[1] for k,v in funcs),'de',len(data))
md=Cs(CS_ARCH_X86,CS_MODE_64); md.detail=False
hist=collections.Counter(); groups=collections.Counter(); nins=0; indjmp=0; indcall=0
for a,(n,sz) in funcs:
    off=a-base
    for i in md.disasm(data[off:off+sz],a):
        nins+=1; hist[i.mnemonic]+=1
        if i.mnemonic=='jmp' and not i.op_str.startswith('0x'): indjmp+=1
        if i.mnemonic=='call' and not i.op_str.startswith('0x'): indcall+=1
print('instrucciones:',nins,'mnemonicos distintos:',len(hist),'jmp indirectos:',indjmp,'call indirectos:',indcall)
print(' '.join(f'{k}:{v}' for k,v in hist.most_common()))
