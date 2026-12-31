#!/usr/bin/env python3
"""The editor: colours, typing, undo, find and replace, a save that keeps rights, tags and line ends, and the way back after a crash."""
import os, signal, stat, subprocess, sys, time, tempfile
bad = 0
def ok(n, c, x=''):
    global bad; bad += not c; print('PASS' if c else 'FAIL', n, x, flush=True)
W = tempfile.mkdtemp(prefix='krox-edit.'); env = dict(os.environ, DISPLAY=':80', HOME=W, XDG_RUNTIME_DIR=W, GDK_BACKEND='x11', GTK_A11Y='none', NO_AT_BRIDGE='1'); env.pop('XDG_CACHE_HOME', 0); R = os.path.dirname(os.path.abspath(__file__)) + '/..'; B = R + '/build/'
x = subprocess.Popen(['Xvfb', ':80', '-screen', '0', '1280x800x24'], stderr=subprocess.DEVNULL); time.sleep(1); wm = subprocess.Popen([B + 'krox-wm'], env=env, stderr=subprocess.DEVNULL); time.sleep(.5)
X = lambda *a: subprocess.run(['xdotool', *map(str, a)], env=env, capture_output=True, text=True).stdout.strip(); shot = lambda n: subprocess.run(['import', '-window', 'root', f'/tmp/ed_{n}.png'], env=env)
def start(*f): p = subprocess.Popen([B + 'krox-edit', *f], env=env, stderr=open(W + '/err', 'a')); time.sleep(1.6); w = X('search', '--class', 'krox-edit').split()[-1]; X('windowfocus', w); time.sleep(.2); return p
c = W + '/deneme.c'; open(c, 'w').write('int main(void) {\r\n    return 0; /* uzun\r\n yorum */\r\n}\r\n'); os.chmod(c, 0o640); os.setxattr(c, 'user.krox.tags', 'Okul'.encode())
p = start(c); X('key', 'End'); X('key', 'Return'); X('type', 'puts("selam");'); time.sleep(.3); shot('c'); X('key', 'ctrl+s'); time.sleep(.4); t = open(c, newline='').read()
ok('typed, indented, saved, line ends kept', t == 'int main(void) {\r\n    puts("selam");\r\n    return 0; /* uzun\r\n yorum */\r\n}\r\n', repr(t)); ok('rights and tags kept', stat.S_IMODE(os.stat(c).st_mode) == 0o640 and os.getxattr(c, 'user.krox.tags') == b'Okul'); ok('nothing left beside it', [f for f in os.listdir(W) if 'krox-' in f] == [])
X('key', *['ctrl+z'] * 6); time.sleep(.2); X('key', 'ctrl+s'); time.sleep(.3); ok('undo to the start', open(c, newline='').read() == 'int main(void) {\r\n    return 0; /* uzun\r\n yorum */\r\n}\r\n', repr(open(c, newline='').read())); X('key', *['ctrl+y'] * 6); X('key', 'ctrl+s'); time.sleep(.3); ok('and forward again', open(c, newline='').read() == t)
X('key', 'ctrl+f'); time.sleep(.2); X('type', 'selam'); time.sleep(.3); X('key', 'Tab'); X('type', 'merhaba'); X('key', 'Return'); time.sleep(.2); shot('find'); X('key', 'Escape', 'ctrl+s'); time.sleep(.3); ok('replace', 'puts("merhaba")' in open(c).read())
X('type', 'KAYBOLMASIN'); time.sleep(3.6); p.send_signal(signal.SIGKILL); p.wait(); p = start(); shot('recover'); X('key', 'Return'); time.sleep(.6); X('key', 'ctrl+s'); time.sleep(.4); ok('back after a crash', 'KAYBOLMASIN' in open(c).read()); X('key', 'ctrl+w'); time.sleep(.4); ok('closes', p.poll() == 0, p.poll())
big = W + '/big.py'; open(big, 'w').write('def f(x):\n    """uzun\n    yazı"""\n    return x + 1  # yorum\n' * 20000); t0 = time.time(); p = start(big + ':40000'); a = sum(map(int, open(f'/proc/{p.pid}/stat').read().rsplit(')', 1)[1].split()[11:13])); shot('big'); ok('80000 lines', p.poll() is None, f'{a * 10} ms of processor'); X('type', 'x'); time.sleep(.2); X('key', 'ctrl+z'); p.kill()
e = open(W + '/err').read(); ok('no complaints', not e.strip(), e[:400]); wm.terminate(); x.terminate(); sys.exit(bad)
