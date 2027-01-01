from lib import *
T = tempfile.mkdtemp(); X = T + '/bir şey ığ/'; os.mkdir(X); src = ROOT + '/tests/hello.c'
def cc(bits, out, *f): subprocess.run([('x86_64' if bits == 64 else 'i686') + '-w64-mingw32-gcc', src, '-o', X + out, *f], check=True)
cc(64, 'g64.exe', '-mwindows'); cc(32, 'g32.exe', '-mwindows'); cc(64, 'c64.exe', '-DCON'); cc(64, 'lib.exe', '-shared', '-DCON')
cc(64, 'drv.exe', '-DCON', '-Wl,--subsystem,native')
d = open(X + 'g64.exe', 'rb').read()
def put(n, b): open(X + n, 'wb').write(b)
put('cut.exe', d[:len(d) // 2]); put('tiny.exe', b'MZ'); put('empty.exe', b''); put('html.exe', b'<html>not found')
o = int.from_bytes(d[60:64], 'little'); put('arm.exe', d[:o+4] + b'\x64\xaa' + d[o+6:]); put('dos.exe', b'MZ' + b'\x1c\x00' * 31 + b'\0' * 200); put('evil.exe', d[:o+6] + b'\xff\xff' + b'\xff' * 400)
def k(f): return subprocess.run([B + 'krox-run', '--check', X + f], capture_output=True, text=True).stdout.strip()
for f, w in {'g64.exe': 'win64', 'g32.exe': 'win32', 'c64.exe': 'win64 console', 'lib.exe': 'library console', 'drv.exe': 'driver', 'cut.exe': 'broken', 'tiny.exe': 'broken', 'empty.exe': 'not', 'html.exe': 'not', 'arm.exe': 'arm', 'dos.exe': 'dos', 'evil.exe': 'broken', 'none.exe': 'noread'}.items(): ok(f'{f} is {w}', k(f) == w or print(k(f)))
import random; random.seed(1); crashed = 0
for i in range(400):
    b = bytearray(d[:4096]); [b.__setitem__(random.randrange(len(b) if i % 2 else 600), random.randrange(256)) for _ in range(12)]; b[:2] = b'MZ'; put('fuzz.exe', bytes(b[:random.randrange(2, 4096)]))
    crashed += subprocess.run([B + 'krox-run', '--check', X + 'fuzz.exe'], capture_output=True).returncode != 0
ok('400 scrambled files crash nothing', crashed == 0)
# a pretend Wine, to see what is asked of it and what the person is told
F = T + '/bin'; os.mkdir(F); open(F + '/wine', 'w').write('#!/bin/sh\npwd > $T/pwd; for a; do printf "%s\\n" "$a"; done > $T/args; echo "$WINEDLLOVERRIDES" > $T/ov\n[ -f $T/miss ] && echo "0024:err:module:import_dll Library FOO.dll (which is needed by L\\"x\\") not found" >&2 && exit 53\n[ -f $T/slow ] && rm $T/slow && echo "0110:err:winediag:nodrv_CreateWindow The explorer process failed to start." >&2 && exit 255\n[ -f $T/bad ] && exit 5; sleep 1; exit 0\n'); os.chmod(F + '/wine', 0o755)
screen(72); os.environ.update(KROX_LANG='en', T=T, PATH=F + ':' + os.environ['PATH'], KROX_DXVK='0'); start([B + 'krox-wm']); time.sleep(.5)
open(T + '/slow', 'w').close(); p = subprocess.run([B + 'krox-run', X + 'g64.exe'], stdin=subprocess.DEVNULL); ok('a slow first start is tried again by itself', p.returncode == 0 and not os.path.exists(T + '/slow'))
p = subprocess.run([B + 'krox-run', X + 'g64.exe', 'a b', 'ş'], stdin=subprocess.DEVNULL); ok('spaces and Turkish letters reach the program', open(T + '/args').read().split('\n')[:3] == ['Z:' + (X + 'g64.exe').replace('/', chr(92)), 'a b', 'ş'] and open(T + '/pwd').read().strip() == X[:-1] and p.returncode == 0)
ok('no Vulkan means built-in DirectX', 'd3d11,dxgi,d3d12,d3d12core=b' in open(T + '/ov').read())
def told(f, png, *words):
    p = start([B + 'krox-run', X + f], stdin=subprocess.DEVNULL); w = until(lambda: sh('wmctrl -l | grep -E "cannot be opened|did not start"')); time.sleep(.4); shot(png); sh('xdotool key Return'); r = until(lambda: p.poll() is not None); return w and r
ok('a cut file is explained', told('cut.exe', '/tmp/run-cut.png'))
open(T + '/miss', 'w'); ok('a missing DLL is explained', told('g64.exe', '/tmp/run-dll.png')); os.remove(T + '/miss')
open(T + '/bad', 'w'); ok('a quick crash is explained', told('g64.exe', '/tmp/run-bad.png'))
shutil.rmtree(T); done()
