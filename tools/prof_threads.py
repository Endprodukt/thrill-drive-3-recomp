# prof_threads.py <von s> <bis s> <Ausgabe> [map]: Last je Thread (exakte Zyklen) und Stichproben der Befehlszeiger mit Funktionsnamen;
# wartet auf ps2EntryRunner.exe und misst im Zeitfenster nach dessen Start. Nur Windows.
import ctypes as C,subprocess,time,sys,struct,bisect,re,collections,json
from ctypes import wintypes as w
k=C.WinDLL('kernel32'); ps=C.WinDLL('psapi')
k.OpenProcess.restype=k.OpenThread.restype=k.CreateToolhelp32Snapshot.restype=w.HANDLE
k.GetThreadContext.argtypes=[w.HANDLE,C.c_void_p]
for f in (k.SuspendThread,k.ResumeThread,k.CloseHandle): f.argtypes=[w.HANDLE]
k.GetThreadTimes.argtypes=[w.HANDLE]+[C.c_void_p]*4
k.QueryThreadCycleTime.argtypes=[w.HANDLE,C.c_void_p]
import winreg
HZ=winreg.QueryValueEx(winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,r'HARDWARE\DESCRIPTION\System\CentralProcessor\0'),'~MHz')[0]*1e6
class TE(C.Structure): _fields_=[('s',w.DWORD),('u',w.DWORD),('tid',w.DWORD),('pid',w.DWORD),('a',w.LONG),('b',w.LONG),('f',w.DWORD)]
class MI(C.Structure): _fields_=[('base',C.c_void_p),('size',w.DWORD),('entry',C.c_void_p)]
t0=time.time(); a,b,out=float(sys.argv[1]),float(sys.argv[2]),sys.argv[3]
MAP=sys.argv[4] if len(sys.argv)>4 else 'F:/Thrill Drive 3 Recomp/tools/ext/PS2Recomp/out/ninja/ps2xRuntime/ps2EntryRunner.map'
def pid():
    o=subprocess.run(['tasklist','/FI','IMAGENAME eq ps2EntryRunner.exe','/FO','CSV','/NH'],capture_output=True,text=True).stdout
    return int(o.split(',')[1].strip('"')) if 'ps2Entry' in o else None
p=None
while not p: time.sleep(.5); p=pid()
t0=time.time()-1
time.sleep(max(0,t0+a-time.time()))
h=k.OpenProcess(0x1FFFFF,False,p)
def threads():
    sn=k.CreateToolhelp32Snapshot(4,0); te=TE(); te.s=C.sizeof(TE); T=[]
    ok=k.Thread32First(w.HANDLE(sn),C.byref(te))
    while ok:
        if te.pid==p:T.append(te.tid)
        ok=k.Thread32Next(w.HANDLE(sn),C.byref(te))
    k.CloseHandle(sn); return T
H={t:k.OpenThread(0x1FFFFF,False,t) for t in threads()}
def times():
    r={}
    for t,th in H.items():
        x=(C.c_ulonglong*4)(); k.GetThreadTimes(th,C.byref(x,0),C.byref(x,8),C.byref(x,16),C.byref(x,24)); cy=C.c_ulonglong(); k.QueryThreadCycleTime(th,C.byref(cy)); r[t]=(x[2]/1e7,x[3]/1e7,cy.value/HZ)
    return r
c0=times(); w0=time.time(); time.sleep(2); c1=times()
act=[t for t in H if c1[t][2]-c0[t][2]>0.002]
raw=C.create_string_buffer(1300); ctx=(C.addressof(raw)+15)&~15
S={t:collections.Counter() for t in act}; n=0
while time.time()<t0+b:
    for t in act:
        th=H[t]; k.SuspendThread(th); C.memmove(ctx+0x30,struct.pack('<I',0x100001),4)
        if k.GetThreadContext(th,ctx): S[t][struct.unpack_from('<Q',raw,ctx-C.addressof(raw)+0xF8)[0]]+=1
        k.ResumeThread(th)
    n+=1; time.sleep(0.002)
c2=times(); w2=time.time()
mods=(C.c_void_p*512)(); need=w.DWORD(); ps.EnumProcessModules(w.HANDLE(h),mods,C.sizeof(mods),C.byref(need)); M=[]
for i in range(need.value//8):
    mi=MI(); ps.GetModuleInformation(w.HANDLE(h),C.c_void_p(mods[i]),C.byref(mi),C.sizeof(mi)); nm=C.create_unicode_buffer(260)
    ps.GetModuleBaseNameW(w.HANDLE(h),C.c_void_p(mods[i]),nm,260); M.append((mi.base,mi.size,nm.value))
names=[]
for line in open(MAP,encoding='utf-8',errors='replace'):
    m=re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s',line,re.I)
    if m: names.append((int(m.group(2),16)-0x140000000,m.group(1)))
names.sort(); st=[x[0] for x in names]; base=M[0][0]
def where(rip):
    for mb,ms,nm in M:
        if mb<=rip<mb+ms:
            if mb==base:
                i=bisect.bisect_right(st,rip-mb)-1; return names[i][1] if i>=0 else 'exe?'
            return '<'+nm+'>'
    return '<?>'
res=[]
for t in act:
    cpu=c2[t][2]-c0[t][2]; tick=c2[t][0]+c2[t][1]-c0[t][0]-c0[t][1]; F=collections.Counter()
    for rip,c in S[t].items(): F[where(rip)]+=c
    tot=sum(F.values()) or 1
    res.append((cpu/(w2-w0)*100,tick/(w2-w0)*100,t,[(nm,c/tot*100) for nm,c in F.most_common(28)]))
res.sort(reverse=True)
with open(out,'w',encoding='utf-8') as f:
    f.write('wall %.1fs rounds %d total %.1f%% of a core\n'%(w2-w0,n,sum(r[0] for r in res)))
    for cpu,kern,t,top in res:
        f.write('\nthread %d: %.1f%% by cycles (%.1f%% by ticks)\n'%(t,cpu,kern))
        for nm,pc in top: f.write('  %5.1f%%  %s\n'%(pc,nm[:110]))
