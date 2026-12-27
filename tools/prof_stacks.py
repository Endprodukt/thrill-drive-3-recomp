# prof_stacks.py <von s> <bis s> <Ausgabe> <Last-min %> <Last-max %>: Aufrufketten der Threads, deren Last im Bereich liegt (wo ein Thread wartet);
# wartet auf ps2EntryRunner.exe; Namen aus der PDB neben der EXE. Nur Windows.
import ctypes as C,subprocess,time,sys,struct,collections
from ctypes import wintypes as w
k=C.WinDLL('kernel32'); d=C.WinDLL('dbghelp')
k.OpenProcess.restype=k.OpenThread.restype=k.CreateToolhelp32Snapshot.restype=w.HANDLE
k.GetThreadContext.argtypes=[w.HANDLE,C.c_void_p]; k.QueryThreadCycleTime.argtypes=[w.HANDLE,C.c_void_p]
for f in (k.SuspendThread,k.ResumeThread,k.CloseHandle): f.argtypes=[w.HANDLE]
class TE(C.Structure): _fields_=[('s',w.DWORD),('u',w.DWORD),('tid',w.DWORD),('pid',w.DWORD),('a',w.LONG),('b',w.LONG),('f',w.DWORD)]
class ADDR(C.Structure): _fields_=[('Offset',C.c_ulonglong),('Segment',w.WORD),('Mode',C.c_int)]
class SF(C.Structure): _fields_=[('AddrPC',ADDR),('AddrReturn',ADDR),('AddrFrame',ADDR),('AddrStack',ADDR),('AddrBStore',ADDR),('FuncTableEntry',C.c_void_p),('Params',C.c_ulonglong*4),('Far',w.BOOL),('Virtual',w.BOOL),('Reserved',C.c_ulonglong*3),('KdHelp',C.c_ulonglong*30)]
class SYM(C.Structure): _fields_=[('SizeOfStruct',w.ULONG),('TypeIndex',w.ULONG),('Reserved',C.c_ulonglong*2),('Index',w.ULONG),('Size',w.ULONG),('ModBase',C.c_ulonglong),('Flags',w.ULONG),('Value',C.c_ulonglong),('Address',C.c_ulonglong),('Register',w.ULONG),('Scope',w.ULONG),('Tag',w.ULONG),('NameLen',w.ULONG),('MaxNameLen',w.ULONG),('Name',C.c_char*512)]
class IMG(C.Structure): _fields_=[('SizeOfStruct',w.DWORD),('BaseOfImage',C.c_ulonglong),('ImageSize',w.DWORD),('TimeDateStamp',w.DWORD),('CheckSum',w.DWORD),('NumSyms',w.DWORD),('SymType',C.c_int),('ModuleName',C.c_char*32),('rest',C.c_char*3000)]
d.StackWalk64.argtypes=[w.DWORD,w.HANDLE,w.HANDLE,C.c_void_p,C.c_void_p,C.c_void_p,C.c_void_p,C.c_void_p,C.c_void_p]
d.SymFromAddr.argtypes=[w.HANDLE,C.c_ulonglong,C.c_void_p,C.c_void_p]; d.SymInitialize.argtypes=[w.HANDLE,C.c_char_p,w.BOOL]
d.SymGetModuleInfo64.argtypes=[w.HANDLE,C.c_ulonglong,C.c_void_p]
d.SymFunctionTableAccess64.argtypes=[w.HANDLE,C.c_ulonglong]; d.SymFunctionTableAccess64.restype=C.c_void_p
d.SymGetModuleBase64.argtypes=[w.HANDLE,C.c_ulonglong]; d.SymGetModuleBase64.restype=C.c_ulonglong
a,b,out,lo,hi=float(sys.argv[1]),float(sys.argv[2]),sys.argv[3],float(sys.argv[4]),float(sys.argv[5])
def pid():
    o=subprocess.run(['tasklist','/FI','IMAGENAME eq ps2EntryRunner.exe','/FO','CSV','/NH'],capture_output=True,text=True).stdout
    return int(o.split(',')[1].strip('"')) if 'ps2Entry' in o else None
p=None
while not p: time.sleep(.5); p=pid()
t0=time.time()-1; time.sleep(max(0,t0+a-time.time()))
h=k.OpenProcess(0x1FFFFF,False,p)
sn=k.CreateToolhelp32Snapshot(4,0); te=TE(); te.s=C.sizeof(TE); H={}
ok=k.Thread32First(w.HANDLE(sn),C.byref(te))
while ok:
    if te.pid==p: H[te.tid]=k.OpenThread(0x1FFFFF,False,te.tid)
    ok=k.Thread32Next(w.HANDLE(sn),C.byref(te))
def cyc():
    r={}
    for t,th in H.items():
        c=C.c_ulonglong(); k.QueryThreadCycleTime(th,C.byref(c)); r[t]=c.value
    return r
c0=cyc(); time.sleep(2); c1=cyc()
pick=[t for t in H if lo<=(c1[t]-c0[t])/2/3.5e9*100<=hi]
d.SymSetOptions(0x4|0x2); d.SymInitialize(h,None,True)
raw=C.create_string_buffer(1300); ctx=(C.addressof(raw)+15)&~15
S={t:collections.Counter() for t in pick}
def name(pc):
    s=SYM(); s.SizeOfStruct=88; s.MaxNameLen=500; disp=C.c_ulonglong(); m=IMG(); m.SizeOfStruct=C.sizeof(IMG)
    mod=m.ModuleName.decode() if d.SymGetModuleInfo64(h,pc,C.byref(m)) else '?'
    return mod+'!'+(s.Name.decode(errors='replace')[:70] if d.SymFromAddr(h,pc,C.byref(disp),C.byref(s)) else hex(pc))
cache={}
while time.time()<t0+b:
    for t in pick:
        th=H[t]; k.SuspendThread(th); C.memset(ctx,0,1232); C.memmove(ctx+0x30,struct.pack('<I',0x10000B),4); fr=[]
        if k.GetThreadContext(th,ctx):
            o=ctx-C.addressof(raw); rip,=struct.unpack_from('<Q',raw,o+0xF8); rsp,=struct.unpack_from('<Q',raw,o+0x98); rbp,=struct.unpack_from('<Q',raw,o+0xA0)
            sf=SF(); sf.AddrPC.Offset=rip; sf.AddrPC.Mode=3; sf.AddrStack.Offset=rsp; sf.AddrStack.Mode=3; sf.AddrFrame.Offset=rbp; sf.AddrFrame.Mode=3
            for i in range(14):
                if not d.StackWalk64(0x8664,h,th,C.byref(sf),ctx,None,d.SymFunctionTableAccess64,d.SymGetModuleBase64,None) or not sf.AddrPC.Offset: break
                fr.append(sf.AddrPC.Offset)
        k.ResumeThread(th)
        S[t][tuple(fr)]+=1
    time.sleep(0.01)
with open(out,'w',encoding='utf-8') as f:
    for t in pick:
        f.write('\nthread %d: %d samples\n'%(t,sum(S[t].values()))); G=collections.Counter()
        for fr,c in S[t].items():
            nm=[]
            for pc in fr:
                if pc not in cache: cache[pc]=name(pc)
                nm.append(cache[pc])
            # zeige die Kette ab dem ersten Rahmen ausserhalb von ntdll/KERNELBASE
            keep=[x for x in nm if not x.startswith(('ntdll','KERNELBASE','win32u'))][:5]
            G[(nm[0] if nm else '?')+'  <=  '+' <= '.join(keep)]+=c
        for g,c in G.most_common(14): f.write('  %5.1f%%  %s\n'%(c/sum(S[t].values())*100,g[:330]))
