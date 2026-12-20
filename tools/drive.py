# Startet die native Version, spielt Tasten ab und legt Bilder in work/shots ab (Übersicht: sheet.png).
# drive.py <Sekunden> <Ereignis...>: t:kVK[,ms] (Taste), t:s (Bild d<t>.png), t:dVK / t:uVK (halten/loslassen)
import sys,time,os,subprocess,ctypes as C
from ctypes import wintypes as T
from PIL import Image
u=C.windll.user32;g=C.windll.gdi32;u.SetProcessDPIAware()
for f in ('GetDC','GetWindowDC'):getattr(u,f).restype=C.c_void_p
g.CreateCompatibleDC.restype=g.CreateCompatibleBitmap.restype=C.c_void_p
R=os.path.dirname(os.path.dirname(os.path.abspath(__file__))).replace('\\','/')+'/';O=R+'work/shots/';os.makedirs(O,exist_ok=True)
env=dict(os.environ,TD3_TEST_KEYS='1')
p=subprocess.Popen([R+'tools/ext/PS2Recomp/out/ninja/ps2xRuntime/ps2EntryRunner.exe','td3.elf'],cwd=R+'work/elf',stdout=open(R+'work/elf/run.log','wb'),stderr=subprocess.STDOUT,env=env)
t0=time.time()
def win():
    r=[]
    @C.WINFUNCTYPE(C.c_bool,C.c_void_p,C.c_void_p)
    def cb(h,l):
        q=T.DWORD();u.GetWindowThreadProcessId(C.c_void_p(h),C.byref(q))
        if q.value==p.pid and u.IsWindowVisible(C.c_void_p(h)):r.append(h)
        return True
    u.EnumWindows(cb,None);return r[-1] if r else None
def key(v,up):
    sc=u.MapVirtualKeyW(v,0);l=1|sc<<16|(1<<24 if 0x21<=v<=0x28 else 0)|(0xC0000000 if up else 0)
    u.PostMessageW(C.c_void_p(win()),0x101 if up else 0x100,C.c_void_p(v),C.c_void_p(l))
def shot(n):
    h=C.c_void_p(win());r=T.RECT();u.GetWindowRect(h,C.byref(r));w,t=r.right-r.left,r.bottom-r.top
    d=C.c_void_p(u.GetWindowDC(h));m=C.c_void_p(g.CreateCompatibleDC(d));b=C.c_void_p(g.CreateCompatibleBitmap(d,w,t));g.SelectObject(m,b);u.PrintWindow(h,m,2)
    class BI(C.Structure):_fields_=[('s',T.DWORD),('w',T.LONG),('h',T.LONG),('p',T.WORD),('b',T.WORD),('c',T.DWORD),('i',T.DWORD),('x',T.LONG),('y',T.LONG),('u',T.DWORD),('m',T.DWORD)]
    i=BI(40,w,-t,1,32,0,0,0,0,0,0);buf=C.create_string_buffer(w*t*4);g.GetDIBits(m,b,0,t,buf,C.byref(i),0)
    Image.frombuffer('RGB',(w,t),buf,'raw','BGRX',0,1).save(O+f'd{n}.png');g.DeleteObject(b);g.DeleteDC(m);u.ReleaseDC(h,d)
ev=[]
for a in sys.argv[2:]:
    t,e=a.split(':');t=float(t)
    if e[0]=='k':
        v,_,ms=e[1:].partition(',');ev+=[(t,'d',int(v,16)),(t+int(ms or 150)/1000,'u',int(v,16))]
    elif e=='s':ev.append((t,'s',f'{t:g}'))
    else:ev.append((t,e[0],int(e[1:],16)))
shots=[]
try:
    for t,k,v in sorted(ev,key=lambda x:x[0]):
        time.sleep(max(0,t0+t-time.time()))
        if p.poll() is not None:print('beendet',p.returncode,time.time()-t0);break
        if k=='s':shot(v);shots.append(v)
        else:key(v,k=='u')
    time.sleep(max(0,t0+float(sys.argv[1])-time.time()) if p.poll() is None else 0)
finally:
    print('poll',p.poll());p.kill()
if shots:
    ims=[Image.open(O+f'd{n}.png') for n in shots];w,h=ims[0].size;c=3;s=Image.new('RGB',(w*c,h*-(-len(ims)//c)))
    for i,m in enumerate(ims):s.paste(m,(i%c*w,i//c*h))
    s.save(O+'sheet.png')
