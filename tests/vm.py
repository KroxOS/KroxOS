"""Drives a KroxOS image in QEMU: serial shell, keys, mouse, pictures."""
import json, os, re, socket, subprocess, time, sys
class VM:
    def __init__(s, iso, extra=(), uefi=False, mem=2048, tag='vm', usb=False, fast=False):
        s.tag = tag; s.q = f'/tmp/{tag}.qmp'; s.s = f'/tmp/{tag}.ser'
        for f in (s.q, s.s):
            if os.path.exists(f): os.unlink(f)
        nic = 'virtio-net-pci' if fast else 'e1000'
        a = ['qemu-system-x86_64', '-M', 'q35', '-cpu', 'max,smap=off', '-m', str(mem), '-smp', '2', '-accel', 'tcg,thread=multi', '-display', 'none', '-vga', 'std',
             '-qmp', f'unix:{s.q},server,nowait', '-serial', f'unix:{s.s},server,nowait', '-usb', '-device', 'usb-tablet', '-nic', f'user,model={nic}', '-device', 'intel-hda', '-device', 'hda-duplex,audiodev=a', '-audiodev', 'none,id=a', *extra]
        a += ['-drive', f'file={iso},format=raw,if=none,id=stick,readonly=on', '-device', 'usb-ehci', '-device', 'usb-storage,drive=stick,removable=on,bootindex=1'] if usb else (['-drive', f'file={iso},format=raw,if=none,id=os,readonly=on', '-device', 'virtio-blk,drive=os,bootindex=0'] if fast else ['-cdrom', iso, '-boot', 'd'])
        if uefi:    # Secure Boot on, with Microsoft's keys, as on a shop PC
            subprocess.run(['cp', '/usr/share/OVMF/OVMF_VARS_4M.ms.fd', f'/tmp/{tag}.vars'])
            a[a.index('q35')] = 'q35,smm=on'
            a += ['-global', 'driver=cfi.pflash01,property=secure,value=on', '-drive', 'if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.ms.fd', '-drive', f'if=pflash,format=raw,file=/tmp/{tag}.vars']
        s.t0 = time.time(); s.p = subprocess.Popen(a, stderr=open(f'/tmp/{tag}.err', 'w')); time.sleep(1.5)
        s.qs = socket.socket(socket.AF_UNIX); s.qs.connect(s.q); s.qf = s.qs.makefile('rw'); s.qf.readline(); s.cmd('qmp_capabilities')
        s.ss = socket.socket(socket.AF_UNIX); s.ss.connect(s.s); s.ss.settimeout(.5); s.log = ''; s.w = s.h = 0
    def cmd(s, c, **a):
        s.qf.write(json.dumps({'execute': c, 'arguments': a}) + '\n'); s.qf.flush()
        while True:
            r = json.loads(s.qf.readline())
            if 'return' in r or 'error' in r: return r
    def shot(s, name):
        s.cmd('screendump', filename=f'/tmp/{s.tag}.ppm'); time.sleep(.3)
        with open(f'/tmp/{s.tag}.ppm', 'rb') as f: f.readline(); s.w, s.h = map(int, f.readline().split())
        subprocess.run(['convert', f'/tmp/{s.tag}.ppm', name]); return name
    def pump(s):
        try: s.log += s.ss.recv(65536).decode('utf8', 'replace')
        except (socket.timeout, BlockingIOError): pass
    def wait(s, pat, t):
        e = time.time() + t
        while time.time() < e:
            s.pump()
            if re.search(pat, s.log): return True
        return False
    def login(s, t=600):
        e = time.time() + t
        while time.time() < e:
            if s.wait('login: ', 5): break
        else: return False
        s.log = ''; s.ss.sendall(b'krox\n'); time.sleep(6); s.sh('stty -echo cols 300; bind "set enable-bracketed-paste off"; export DISPLAY=:0 XAUTHORITY=/home/krox/.Xauthority'); return True
    def sh(s, c, t=120):
        s.log = ''; m = f'Z{int(time.time()*1000)}Z'; s.ss.sendall(f"{c}; echo {m[:3]}''{m[3:]}\n".encode())
        s.wait(m, t); return s.log.split(m)[0].replace('\r', '').strip()
    def key(s, *k, hold=60):
        for x in k: s.cmd('send-key', keys=[{'type': 'qcode', 'data': q} for q in x.split('-')], **{'hold-time': hold}); time.sleep(.25)
    def mouse(s, x, y, *b):
        s.cmd('input-send-event', events=[{'type': 'abs', 'data': {'axis': 'x', 'value': int(x * 32767 / s.w)}}, {'type': 'abs', 'data': {'axis': 'y', 'value': int(y * 32767 / s.h)}}]); time.sleep(.15)
        for i in b:
            for d in (True, False): s.cmd('input-send-event', events=[{'type': 'btn', 'data': {'button': i, 'down': d}}]); time.sleep(.05)
    def kill(s): s.p.kill(); s.p.wait()
