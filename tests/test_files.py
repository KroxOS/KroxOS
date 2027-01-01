#!/usr/bin/env python3
"""The file manager with 60 000 files: how long the window does not answer while it reads, and what the search and the views show."""
import os, subprocess, sys, time, tempfile
bad = 0
def ok(n, c, x=''):
    global bad; bad += not c; print('PASS' if c else 'FAIL', n, x, flush=True)
W = tempfile.mkdtemp(prefix='krox-files.'); env = dict(os.environ, DISPLAY=':79', HOME=W, XDG_RUNTIME_DIR=W, GDK_BACKEND='x11', GTK_A11Y='none', NO_AT_BRIDGE='1'); B = os.path.dirname(os.path.abspath(__file__)) + '/../build/'
os.makedirs(W + '/büyük'); [open(f'{W}/büyük/dosya{i:05d}.txt', 'w').close() for i in range(30000)]
for a in range(100): os.makedirs(f'{W}/d{a}/içi'); [open(f'{W}/d{a}/içi/not {i} şöyle.txt', 'w').close() for i in range(300)]
open(W + '/kocaman.bin', 'wb').truncate(3 << 30); open(W + '/okul.txt', 'w').write('matematik\nödev\n'); os.setxattr(W + '/okul.txt', 'user.krox.tags', 'Okul'.encode())
x = subprocess.Popen(['Xvfb', ':79', '-screen', '0', '1280x800x24'], stderr=subprocess.DEVNULL); time.sleep(1); wm = subprocess.Popen([B + 'krox-wm'], env=env, stderr=subprocess.DEVNULL); time.sleep(.5)
X = lambda *a: subprocess.run(['xdotool', *map(str, a)], env=env, capture_output=True, text=True).stdout.strip()
shot = lambda n: subprocess.run(['import', '-window', 'root', f'/tmp/fm_{n}.png'], env=env)
f = subprocess.Popen([B + 'krox-files', W], env=env, stderr=open(W + '/err', 'w')); time.sleep(2.5); w = X('search', '--class', 'krox-files').split()[-1]; X('windowfocus', w); shot('home')
t = time.time(); g = X('getwindowgeometry', w); X('key', 'ctrl+l'); time.sleep(.3); X('key', 'ctrl+a'); X('type', W + '/büyük'); a = [int(v) for v in open(f'/proc/{f.pid}/stat').read().rsplit(')', 1)[1].split()[11:13]]; X('key', 'Return'); time.sleep(.35); shot('early'); time.sleep(2); b = [int(v) for v in open(f'/proc/{f.pid}/stat').read().rsplit(')', 1)[1].split()[11:13]]; shot('big'); print('    30000 files in one folder cost', (sum(b) - sum(a)) * 10, 'ms of processor')
X('key', 'alt+Left'); time.sleep(.5); X('key', 'ctrl+f'); time.sleep(.2); X('type', 'not 299 soyle'); time.sleep(1.5); shot('search'); X('key', 'Escape'); time.sleep(.3)
X('mousemove', 700, 230, 'click', 1); X('key', 'End'); X('key', 'F3'); time.sleep(.5); shot('pane')
for n, y in (('recent', 497), ('big', 532), ('tags', 568)): X('mousemove', 240, y, 'click', 1); time.sleep(1.2); shot('v_' + n); X('key', 'Escape'); time.sleep(.2)
ok('still runs', f.poll() is None); ok('no complaints', not open(W + '/err').read().strip(), open(W + '/err').read()[:300]); f.terminate(); wm.terminate(); x.terminate(); sys.exit(bad)
