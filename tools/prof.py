# prof.py <exe-name> <samples> <interval_s> : sample thread RIPs + short stack walk, resolve via dbghelp
import ctypes as C, ctypes.wintypes as W, sys, time, collections
k=C.WinDLL('kernel32',use_last_error=True); dbg=C.WinDLL('dbghelp')
name=sys.argv[1].lower(); N=int(sys.argv[2]); dt=float(sys.argv[3])
class PE(C.Structure):_fields_=[('dwSize',W.DWORD),('cntUsage',W.DWORD),('th32ProcessID',W.DWORD),('th32DefaultHeapID',C.c_void_p),('th32ModuleID',W.DWORD),('cntThreads',W.DWORD),('th32ParentProcessID',W.DWORD),('pcPriClassBase',C.c_long),('dwFlags',W.DWORD),('szExeFile',C.c_wchar*260)]
class TE(C.Structure):_fields_=[('dwSize',W.DWORD),('cntUsage',W.DWORD),('th32ThreadID',W.DWORD),('th32OwnerProcessID',W.DWORD),('tpBasePri',C.c_long),('tpDeltaPri',C.c_long),('dwFlags',W.DWORD)]
k.CreateToolhelp32Snapshot.restype=W.HANDLE
k.OpenProcess.restype=W.HANDLE; k.OpenThread.restype=W.HANDLE
snap=k.CreateToolhelp32Snapshot(2,0); pe=PE(); pe.dwSize=C.sizeof(PE); pid=None
ok=k.Process32FirstW(snap,C.byref(pe))
while ok:
    if pe.szExeFile.lower()==name: pid=pe.th32ProcessID
    ok=k.Process32NextW(snap,C.byref(pe))
if not pid: sys.exit('no process')
hp=k.OpenProcess(0x1F0FFF,False,pid)
dbg.SymSetOptions(0x2|0x10)  # deferred loads, undname
dbg.SymInitializeW(C.c_void_p(hp),None,True)
class SYM(C.Structure):_fields_=[('SizeOfStruct',W.ULONG),('TypeIndex',W.ULONG),('Reserved',C.c_uint64*2),('Index',W.ULONG),('Size',W.ULONG),('ModBase',C.c_uint64),('Flags',W.ULONG),('Value',C.c_uint64),('Address',C.c_uint64),('Register',W.ULONG),('Scope',W.ULONG),('Tag',W.ULONG),('NameLen',W.ULONG),('MaxNameLen',W.ULONG),('Name',C.c_char*256)]
cache={}
def sym(a):
    if a in cache: return cache[a]
    s=SYM(); s.SizeOfStruct=88; s.MaxNameLen=255; d=C.c_uint64()
    r=s.Name.decode() if dbg.SymFromAddr(C.c_void_p(hp),C.c_uint64(a),C.byref(d),C.byref(s)) else hex(a)
    cache[a]=r; return r
class CTX(C.Structure):
    _pack_=16
    _fields_=[('P',C.c_uint64*6),('ContextFlags',W.DWORD),('MxCsr',W.DWORD),('seg',C.c_uint16*6),('EFlags',W.DWORD),('Dr',C.c_uint64*6),('Rax',C.c_uint64),('Rcx',C.c_uint64),('Rdx',C.c_uint64),('Rbx',C.c_uint64),('Rsp',C.c_uint64),('Rbp',C.c_uint64),('Rsi',C.c_uint64),('Rdi',C.c_uint64),('R',C.c_uint64*8),('Rip',C.c_uint64),('rest',C.c_byte*(1232-256))]
class SF(C.Structure):_fields_=[('AddrPC',C.c_uint64*2),('AddrReturn',C.c_uint64*2),('AddrFrame',C.c_uint64*2),('AddrStack',C.c_uint64*2),('AddrBStore',C.c_uint64*2),('FuncTableEntry',C.c_void_p),('Params',C.c_uint64*4),('Far',W.BOOL),('Virtual',W.BOOL),('Reserved',C.c_uint64*3),('KdHelp',C.c_byte*112)]
FTA=dbg.SymFunctionTableAccess64; GMB=dbg.SymGetModuleBase64
FTA.restype=C.c_void_p; GMB.restype=C.c_uint64
stats=collections.defaultdict(collections.Counter)
for i in range(N):
    snap=k.CreateToolhelp32Snapshot(4,0); te=TE(); te.dwSize=C.sizeof(TE)
    ok=k.Thread32First(snap,C.byref(te)); tids=[]
    while ok:
        if te.th32OwnerProcessID==pid: tids.append(te.th32ThreadID)
        ok=k.Thread32Next(snap,C.byref(te))
    k.CloseHandle(snap)
    for t in tids:
        h=k.OpenThread(0x1FFFFF,False,t)
        if not h: continue
        if k.SuspendThread(h)==0xFFFFFFFF: k.CloseHandle(h); continue
        _b=C.create_string_buffer(C.sizeof(CTX)+16); c=CTX.from_address((C.addressof(_b)+15)&~15); c.ContextFlags=0x10000B
        frames=[]
        g=k.GetThreadContext(h,C.byref(c))
        if not g: print('gtc fail',C.get_last_error(),file=sys.stderr)
        if g:
            sf=SF(); sf.AddrPC[0]=c.Rip; sf.AddrPC[1]=3<<32; sf.AddrFrame[0]=c.Rbp; sf.AddrStack[0]=c.Rsp
            sf.AddrPC=(C.c_uint64*2)(c.Rip,3<<32); sf.AddrFrame=(C.c_uint64*2)(c.Rbp,3<<32); sf.AddrStack=(C.c_uint64*2)(c.Rsp,3<<32)
            for _ in range(int(sys.argv[4]) if len(sys.argv)>4 else 12):
                if not dbg.StackWalk64(0x8664,C.c_void_p(hp),C.c_void_p(h),C.byref(sf),C.byref(c),None,C.cast(FTA,C.c_void_p),C.cast(GMB,C.c_void_p),None): break
                frames.append(sf.AddrPC[0])
        k.ResumeThread(h); k.CloseHandle(h)
        if not frames and g: frames=[c.Rip]
        if frames: stats[t][' < '.join(sym(a) for a in frames)]+=1
    time.sleep(dt)
for t,cn in stats.items():
    tot=sum(cn.values()); print(f'--- thread {t} ({tot} samples)')
    for s,n in cn.most_common(4): print(f'  {n:4d} {s[:900]}')
