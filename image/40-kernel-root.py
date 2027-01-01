#!/usr/bin/env python3
"""40-kernel-root.py ROOT EXTRA OUTDIR : gathers the small system that runs on the Krox kernel:
our desktop, the X server, a shell with the usual tools, and just the libraries and data they use."""
import os, shutil, subprocess, sys, glob, stat
R, X, O = [os.path.abspath(p) for p in sys.argv[1:4]]
here = os.path.dirname(os.path.abspath(__file__)); done = set(); LIB = ['usr/lib/x86_64-linux-gnu', 'usr/lib/x86_64-linux-gnu/systemd', 'usr/lib/x86_64-linux-gnu/pulseaudio', 'usr/lib', 'usr/lib64', 'usr/lib/xorg/modules']
def real(p):
    """resolve inside the root"""
    p = p.lstrip('/'); parts = p.split('/'); cur = ''
    for i, s in enumerate(parts):
        n = os.path.join(cur, s)
        for b in (R, X):
            f = os.path.join(b, n)
            if os.path.lexists(f): break
        if os.path.islink(f):
            t = os.readlink(f); link(n, t); t = t if t.startswith('/') else os.path.normpath('/' + os.path.join(cur, t)); return real('/'.join([t.strip('/')] + parts[i + 1:]))
        cur = n
    return cur
def link(n, t):
    d = os.path.join(O, n)
    if not os.path.lexists(d): os.makedirs(os.path.dirname(d), exist_ok=True); os.symlink(t, d)
def add(p):
    n = real(p); src = next((os.path.join(b, n) for b in (R, X) if os.path.exists(os.path.join(b, n))), None)
    if not src: print('missing', p); return
    if n in done: return
    done.add(n)
    if os.path.isdir(src):
        os.makedirs(os.path.join(O, n), exist_ok=True)
        for e in os.listdir(src): add(os.path.join(n, e))
        return
    if not stat.S_ISREG(os.stat(src).st_mode): return
    d = os.path.join(O, n); os.makedirs(os.path.dirname(d), exist_ok=True); shutil.copy2(src, d)
    with open(src, 'rb') as f: head = f.read(4)
    if head == b'\x7fELF':
        out = subprocess.run(['readelf', '-d', '-l', src], capture_output=True, text=True).stdout
        for l in out.splitlines():
            if '(NEEDED)' in l: lib(l.split('[')[1].split(']')[0])
            if 'program interpreter' in l: add(l.split(': ')[1].rstrip(']'))
def lib(s):
    for d in LIB:
        for b in (R, X):
            if os.path.exists(os.path.join(b, d, s)): add(os.path.join(d, s)); return
    print('missing library', s)
if not os.environ.get('KR_LIB'):
    for l in ('bin', 'sbin', 'lib', 'lib64'): link(l, 'usr/' + l)
    for l in [x for f in ('kernel-root.list', 'kernel-brave.list') if os.path.exists(os.path.join(here, f)) for x in open(os.path.join(here, f))]:
        l = l.split('#')[0].strip()
        if not l: continue
        m = [p[len(b):] for b in (R, X) for p in glob.glob(b + '/' + l)]
        if not m: print('nothing matches', l)
        for p in m: add(p)
    for d in ('tmp', 'run', 'root', 'proc', 'sys', 'dev', 'var/log', 'var/lib', 'var/cache', 'home/krox/Desktop', 'home/krox/Downloads', 'home/krox/Documents', 'home/krox/Pictures', 'mnt'): os.makedirs(os.path.join(O, d), exist_ok=True)
    os.chmod(O + '/tmp', 0o1777)
    shutil.copytree(os.path.join(here, 'kernel-files'), O, dirs_exist_ok=True, symlinks=True)
    for dp, dn, fn in os.walk(O + '/home/krox'):
        os.chown(dp, 1000, 1000)
        for f in fn: os.chown(os.path.join(dp, f), 1000, 1000)
