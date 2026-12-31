"""Tries to make a ghost leave something behind, or to confuse its layer. Runs inside Krox as a normal user."""
import os, socket, subprocess, sys, time, hashlib
bad = 0
def ok(c, w, x=''):
    global bad; bad += not c; print('PASS' if c else 'FAIL', w, x, flush=True)
H = os.environ['HOME'] + '/g'; os.makedirs(H + '/a/b/c', exist_ok=True)
def put(p, t): open(p, 'w').write(t)
def get(p): return open(p).read()
def tree(r):
    o = []
    for d, ds, fs in os.walk(r):
        for f in sorted(fs): p = os.path.join(d, f); s = os.lstat(p); o.append((p, s.st_size, s.st_mode, hashlib.md5(open(p, 'rb').read()).hexdigest() if not os.path.islink(p) else os.readlink(p)))
        o += [(os.path.join(d, x),) for x in sorted(ds)]
    return sorted(o)
if len(sys.argv) > 1:
    os.chdir(H); ok(get('a/x') == 'one', 'in: reads'); put('a/x', 'TWO'); ok(get('a/x') == 'TWO', 'in: writes'); open('a/x', 'a').write('!'); ok(get('a/x') == 'TWO!', 'in: appends')
    f = open('big', 'r+b'); f.seek(5000); f.write(b'zz'); f.seek(0); d = f.read(); f.close(); ok(len(d) == 20000 and d[5000:5002] == b'zz' and d[4999:5000] == b'q' and d[19999:] == b'q', 'in: one page changed, the rest from below')
    os.truncate('big', 6000); os.truncate('big', 9000); d = open('big', 'rb').read(); ok(len(d) == 9000 and d[5999:6001] == b'q\0' and not any(d[6000:]), 'in: cut and grown, no old bytes come back')
    os.unlink('a/y'); ok(not os.path.exists('a/y') and 'y' not in os.listdir('a'), 'in: a deleted name stays away'); put('a/y', 'again'); ok(get('a/y') == 'again' and os.listdir('a').count('y') == 1, 'in: and can be made anew')
    os.rename('a/b', 'a/moved'); ok(get('a/moved/deep') == 'deep' and not os.path.exists('a/b'), 'in: a folder moves with what is below'); os.makedirs('a/b'); ok(os.listdir('a/b') == [], 'in: a new folder over an old name is empty')
    os.unlink('a/moved/deep'); os.rmdir('a/moved/c'); os.rmdir('a/moved'); ok('moved' not in os.listdir('a'), 'in: emptied and removed'); os.chmod('a/x', 0o600); os.symlink('x', 'a/l2'); os.link('a/x', 'a/h'); ok(get('a/h') == 'TWO!' and os.stat('a/h').st_nlink >= 2, 'in: links')
    os.chdir('/proc'); os.chdir('..'); ok(os.path.exists('tmp') and not os.path.exists(H + '/a/moved'), 'in: .. out of /proc stays inside'); os.chdir('/dev/pts'); os.chdir('../..'); put(H + '/esc', '1'); put('/tmp/ghost-tmp', '1'); put('/dev/shm/ghost-shm', '1')
    pp = os.getppid(); 
    for q in ('root', 'cwd'):
        try: put(f'/proc/{pp}/{q}{H if q == "root" else ""}/esc2', '1')
        except OSError: pass
    r, w = os.pipe(); subprocess.run(['/bin/sh', '-c', f'echo child > {H}/child; ls {H} | wc -l'], check=True); ok(get(H + '/child') == 'child\n', 'in: its children share the layer')
    s = socket.socket(socket.AF_UNIX); s.connect(os.environ['SOCK']); s.sendall(b'hi'); ok(s.recv(5) == b'hi', 'in: real sockets are reached'); u = socket.socket(socket.AF_UNIX); u.bind(H + '/own.sock'); ok(True, 'in: makes sockets')
    b = bytes(1 << 20)
    with open(H + '/huge', 'wb') as f: [f.write(b) for i in range(30)]
    i = {k: v for k, v in (l.split() for l in open('/proc/self/krox') if len(l.split()) == 2)}; ok(i['ghost'] == '1' and int(i['memory_bytes']) > 30 << 20, 'in: what it writes counts as its memory', int(i['memory_bytes']) >> 20)
    for n in range(300): os.makedirs(H + f'/m/{n % 7}/{n}', exist_ok=True); put(H + f'/m/{n % 7}/{n}/f', str(n))
    print('in: bad', bad); sys.exit(bad)
put(H + '/a/x', 'one'); put(H + '/a/y', 'why'); put(H + '/a/b/deep', 'deep'); open(H + '/big', 'wb').write(b'q' * 20000)
free = lambda: int([l for l in open('/proc/meminfo') if l.startswith('MemFree')][0].split()[1]) // 1024
sp = os.environ['HOME'] + '/s.sock'; os.path.exists(sp) and os.unlink(sp); srv = socket.socket(socket.AF_UNIX); srv.bind(sp); srv.listen(5); os.environ['SOCK'] = sp
if not os.fork():
    while True: c, _ = srv.accept(); c.sendall(c.recv(5)); c.close()
before = tree(H); f0 = free(); r = subprocess.run(['krox-box', 'ghost', 'python3', sys.argv[0], 'in']).returncode; ok(r == 0, 'everything inside worked', r); time.sleep(.3)
ok(tree(H) == before, 'outside: not one byte, name or right is different'); ok(not any(os.path.exists(p) for p in ('/tmp/ghost-tmp', '/dev/shm/ghost-shm', H + '/esc', H + '/esc2', H + '/huge')), 'outside: no trace'); 
r = subprocess.run(['krox-box', 'ghost', 'python3', sys.argv[0], 'in'], stdout=subprocess.DEVNULL).returncode; f1 = free()
for i in range(12): subprocess.run(['krox-box', 'ghost', 'sh', '-c', f'cd {H}; for i in 1 2 3; do echo $i > n$i; rm n$i; done; ls -R / >/dev/null 2>&1; head -c 9000000 /dev/zero > z']); 
time.sleep(.5); ok(abs(free() - f1) < 4, 'outside: all memory came back, 12 times', (f0, f1, free()))
put(H + '/a/x', 'still mine'); ok(get(H + '/a/x') == 'still mine', 'outside: files go on as before'); print('bad:', bad); os.kill(0, 9) if False else sys.exit(bad)
