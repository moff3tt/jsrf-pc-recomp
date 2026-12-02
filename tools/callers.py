import struct,re,bisect,sys
x=open('game/default.xbe','rb').read()
base=struct.unpack_from('<I',x,0x104)[0]
nsec,sa=struct.unpack_from('<II',x,0x11C)
funcs=sorted(int(m,16) for m in re.findall(r'sub_([0-9A-F]{8})\(void\)',open('src/recomp/gen/recomp_funcs.h').read()))
tg={int(a,16) for a in sys.argv[1:]}
for i in range(nsec):
    fl,v,vs,ra,rs=struct.unpack_from('<IIIII',x,sa-base+i*56)
    d=x[ra:ra+rs]
    for k in range(len(d)-5):
        if d[k] in (0xE8,0xE9):
            t=(v+k+5+struct.unpack_from('<i',d,k+1)[0])&0xffffffff
            if t in tg:
                c=v+k; f=funcs[bisect.bisect_right(funcs,c)-1]; print('%08X <- %s %08X in sub_%08X'%(t,'call' if d[k]==0xE8 else 'jmp',c,f))
    for t in tg:
        for m in re.finditer(re.escape(struct.pack('<I',t)),d):
            print('%08X <- ptr ref at %08X'%(t,v+m.start()))
