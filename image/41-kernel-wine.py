#!/usr/bin/env python3
"""41-kernel-wine.py ROOT OUTDIR OPENED : adds what 64-bit Windows programs need, and no more.
OPENED lists the files Wine opened in a real run (one per line)."""
import os, shutil, subprocess, sys, glob, re
R, O, L = [os.path.abspath(p) for p in sys.argv[1:4]]; W = 'usr/lib/x86_64-linux-gnu/wine'; H = 'home/krox'
here = os.path.dirname(os.path.abspath(__file__)); opened = [l.strip() for l in open(L)]
def cp(rel, dst=None):
    s = os.path.join(R, rel); d = os.path.join(O, dst or rel); os.makedirs(os.path.dirname(d), exist_ok=True); shutil.copy2(s, d); return d
names = {os.path.basename(p).lower() for p in opened if '/x86_64-windows/' in p or '/system32/' in p}
names |= {n + '.dll' for n in 'kernel32 kernelbase ntdll user32 gdi32 win32u advapi32 sechost rpcrt4 combase ole32 oleaut32 msvcrt ucrtbase vcruntime140 vcruntime140_1 msvcp140 msvcp_win msvcp60 msvcr80 msvcr90 msvcr100 msvcr110 msvcr120 msvcp100 msvcp110 msvcp120 shell32 shlwapi shcore comctl32 comdlg32 ws2_32 winmm version setupapi newdev cfgmgr32 crypt32 bcrypt bcryptprimitives ncrypt cryptnet cryptui cryptbase wintrust uxtheme dwmapi imm32 msimg32 usp10 riched20 riched32 msftedit windowscodecs gdiplus propsys iphlpapi dnsapi secur32 userenv wtsapi32 netapi32 mpr psapi dbghelp imagehlp winspool hid dinput8 dinput xinput1_3 xinput1_4 xinput9_1_0 dsound dwrite d2d1 oleacc oleaut32 olepro32 normaliz wininet winhttp urlmon avicap32 msacm32 msvfw32 mmdevapi avrt powrprof ntmarta apphelp aclui credui sensapi textshaping kernel.appcore uiautomationcore wldap32 msasn1 cabinet rsaenh dssenh'.split()}
names |= {n + '.exe' for n in 'cmd conhost explorer regsvr32 rundll32 services svchost winedevice wineboot plugplay rpcss start taskmgr notepad regedit winecfg winedbg wineconsole winver clock winemine msiexec control'.split()} | {'winspool.drv', 'winex11.drv', 'winepulse.drv', 'comctl32.dll', 'mountmgr.sys', 'ntoskrnl.exe', 'winebus.sys', 'wineusb.sys', 'hidclass.sys', 'hidparse.sys', 'winehid.sys', 'nsiproxy.sys', 'ndis.sys', 'http.sys', 'winexinput.sys', 'mouhid.sys', 'cng.sys', 'fltmgr.sys', 'ksecdd.sys', 'netio.sys', 'tdi.sys', 'usbd.sys', 'scsiport.sys', 'mshtml.tlb', 'stdole2.tlb', 'l3codeca.acm', 'joy.cpl', 'appwiz.cpl', 'inetcpl.cpl', 'light.msstyles'}
have = {f.lower(): f for f in os.listdir(os.path.join(R, W, 'x86_64-windows'))}; n = 0
have_api = [f for f in have if f.startswith(('api-ms-', 'ext-ms-'))]
for f in sorted(names | set(have_api)):
    if f not in have: continue
    d = cp(f'{W}/x86_64-windows/{have[f]}'); n += 1; head = open(d, 'rb').read(0x80)
    if head[:2] == b'MZ':
        subprocess.run(['x86_64-w64-mingw32-strip', '--strip-debug', d], stderr=subprocess.DEVNULL); new = open(d, 'rb').read(0x80)
        if new[0x40:0x60] != head[0x40:0x60]: cp(f'{W}/x86_64-windows/{have[f]}')
sys.path.insert(0, here); import importlib.util
spec = importlib.util.spec_from_file_location('kr', os.path.join(here, '40-kernel-root.py')); sys.argv = ['x', R, os.environ.get('EXTRA', R), O]; os.environ['KR_LIB'] = '1'; kr = importlib.util.module_from_spec(spec); spec.loader.exec_module(kr)
for f in glob.glob(f'{R}/{W}/x86_64-unix/*'): 
    if not re.search(r'gstreamer|vulkan|opencl|gphoto|sane|netapi|pcap|capi|v4l', f): kr.add(f[len(R):])
for f in ('wine64', 'wine64-preloader', 'wineserver64'): kr.add('usr/lib/wine/' + f)
for f in opened:
    if f.startswith('/usr/lib/x86_64-linux-gnu/') and '.so' in f and '/wine/' not in f and not re.search(r'LLVM|gallium|dri/|libGL|libEGL|vulkan|swrast|sensors|gst', f) and os.path.exists(R + f): kr.add(f)
for d in ('nls', 'fonts'): shutil.copytree(f'{R}/usr/share/wine/{d}', f'{O}/usr/share/wine/{d}', dirs_exist_ok=True)
cp('usr/share/wine/wine.inf')
# the C: drive: the same files again, as second names of the ones above
P = f'{H}/.wine'; src = f'{R}/{P}'; big = 0
for dp, dn, fn in os.walk(src + '/drive_c'):
    rel = os.path.relpath(dp, src); low = rel.lower()
    if re.search(r'syswow64|microsoft\.net|/mono|winsxs/x86|gecko|windows/installer|\(x86\)|assembly', low): dn[:] = []; continue
    os.makedirs(f'{O}/{P}/{rel}', exist_ok=True)
    for f in fn:
        s = os.path.join(dp, f); d = f'{O}/{P}/{rel}/{f}'; b = f'{O}/{W}/x86_64-windows/{have.get(f.lower(), "-")}'
        if os.path.lexists(d): os.unlink(d)
        if os.path.islink(s): os.symlink(os.readlink(s), d); continue
        if f.lower() in have:
            if os.path.exists(b): os.link(b, d)
            continue
        if low.startswith('drive_c/windows/system32') and f.lower().endswith(('.dll', '.exe')) and os.path.getsize(s) > 1 << 18: big += os.path.getsize(s); continue
        shutil.copy2(s, d)
for f in ('system.reg', 'user.reg', 'userdef.reg', '.update-timestamp'):
    if os.path.exists(f'{src}/{f}'): cp(f'{P}/{f}')
os.makedirs(f'{O}/{P}/dosdevices', exist_ok=True)
for a, t in (('c:', '../drive_c'), ('z:', '/')):
    if not os.path.lexists(f'{O}/{P}/dosdevices/{a}'): os.symlink(t, f'{O}/{P}/dosdevices/{a}')
shutil.copytree(f'{R}/{H}/Apps', f'{O}/{H}/Apps', dirs_exist_ok=True)
for dp, dn, fn in os.walk(f'{O}/{H}'):
    os.lchown(dp, 1000, 1000)
    for f in dn + fn: 
        if not (os.path.exists(os.path.join(dp, f)) and os.stat(os.path.join(dp, f)).st_nlink > 1 and f in fn): os.lchown(os.path.join(dp, f), 1000, 1000)
print(n, 'Windows files; left out', big >> 20, 'MB of others')
