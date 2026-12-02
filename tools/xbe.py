# Usage: python xbe.py <xbe> <funcs.h> addr [addr...]  -> enclosing func + disasm around addr
import sys, struct, re, bisect
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
xbe=open(sys.argv[1],'rb').read()
base=struct.unpack_from('<I',xbe,0x104)[0]
nsec,secaddr=struct.unpack_from('<II',xbe,0x11C)
secs=[]
for i in range(nsec):
    o=secaddr-base+i*56
    fl,va,vs,ra,rs=struct.unpack_from('<IIIII',xbe,o)
    secs.append((va,vs,ra,rs))
def rd(va,n):
    for s in secs:
        if s[0]<=va<s[0]+s[3]:
            off=s[2]+va-s[0]; return xbe[off:off+n]
    return b''
funcs=sorted(int(m,16) for m in re.findall(r'sub_([0-9A-F]{8})\(void\)',open(sys.argv[2]).read()))
md=Cs(CS_ARCH_X86,CS_MODE_32)
mode=sys.argv[3]
for a in sys.argv[4:]:
    a=int(a,16); i=bisect.bisect_right(funcs,a)-1; f=funcs[i]
    print(f'== {a:08X} in sub_{f:08X} (+{a-f:X})')
    if mode=='ret':
        # show the instructions just before the return address
        start=f if a-f<0x60 else a-0x60
        ins=list(md.disasm(rd(f,a-f+8),f))
        ins=[x for x in ins if x.address<a+4]
        for x in ins[-6:]: print(f'   {x.address:08X} {x.mnemonic} {x.op_str}')
    else:
        for x in md.disasm(rd(f,int(mode)),f): print(f'   {x.address:08X} {x.mnemonic} {x.op_str}')
