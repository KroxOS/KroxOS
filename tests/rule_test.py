"""Path rules, the radar and the byte counters of the Krox kernel. Runs inside Krox as a normal user; TCP=host:port of an echo server."""
import os, select, socket, subprocess, sys, time
bad = 0
def ok(c, w, x=''):
    global bad; bad += not c; print('PASS' if c else 'FAIL', w, x, flush=True)
H = os.environ['HOME'] + '/r'
def t(f):
    try: f(); return True
    except OSError as e: return False
def info(p='self'): return dict((l + ' ').split(' ', 1) for l in open(f'/proc/{p}/krox').read().splitlines())
if len(sys.argv) > 1:
    os.read(0, 1); R = lambda p: (lambda: open(H + p).read()); L = lambda p: (lambda: os.listdir(H + p))
    ok(not t(R('/Doc/a')), 'in: a barred file'); ok(not t(L('/Doc')), 'in: a barred list'); ok(t(lambda: os.stat(H + '/Doc/a')), 'in: looking for the name is free'); ok(not t(lambda: os.unlink(H + '/Doc/a')), 'in: not removed'); ok(not t(lambda: os.rename(H + '/Doc/a', H + '/.x')), 'in: not moved away'); ok(not t(lambda: os.rename(H + '/.own/f', H + '/Doc/a')), 'in: not replaced'); ok(not t(lambda: os.truncate(H + '/Doc/a', 0)), 'in: not cut'); ok(not t(lambda: os.link(H + '/Doc/a', H + '/.own/hard')), 'in: not under a second name'); ok(not t(lambda: os.truncate('/etc/passwd', 0)) and not t(lambda: os.link('/etc/shadow', H + '/.own/s')), 'in: nor what belongs to the system')
    ok(not t(lambda: open(H + '/Doc/a', 'a')), 'in: not written'); os.symlink(H + '/Doc/a', H + '/.own/l'); ok(not t(R('/.own/l')), 'in: not through a link'); os.chdir(H + '/.own'); ok(not t(lambda: open('../Doc/a').read()), 'in: not through ..'); ok(t(R('/.own/f')) and t(R('/Doc/open/b')), 'in: the longer rule lets through'); ok(not t(R('/.own/no')), 'in: and bars again'); ok(t(lambda: open('/tmp/r', 'w')), 'in: the rest is free')
    ok(not t(lambda: os.write(os.open('/proc/self/krox', os.O_WRONLY), b'rules 0\n')), 'in: its own rules stay'); ok(not t(lambda: open('/dev/krox-radar')), 'in: no radar for the watched'); r = subprocess.run(['cat', H + '/Doc/a'], capture_output=True); ok(r.returncode != 0, 'in: children the same')
    h, p = os.environ['TCP'].split(':'); s = socket.socket(); s.settimeout(5); ok(not t(lambda: s.connect((h, int(p)))), 'in: no way out'); print('waiting', flush=True); os.read(0, 1); ok(t(R('/Doc/a')), 'in: allowed while it runs'); s = socket.socket(); s.settimeout(5); s.connect((h, int(p))); b = b'x' * 60000; s.sendall(b); n = 0
    while n < 60000: n += len(s.recv(65536))
    i = info(); ok(120000 <= int(i['network_bytes']) < 121000, 'in: network bytes counted', i['network_bytes']); print('in: bad', bad); sys.exit(bad)
os.makedirs(H + '/Doc/open', exist_ok=True); os.makedirs(H + '/.own', exist_ok=True)
for p in ('/Doc/a', '/Doc/open/b', '/.own/f', '/.own/no'): open(H + p, 'w').write('text')
os.path.lexists(H + '/.own/l') and os.unlink(H + '/.own/l')
rd = os.open('/dev/krox-radar', os.O_RDONLY | os.O_NONBLOCK); c = subprocess.Popen([sys.executable, sys.argv[0], 'in'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
def put(s): f = os.open(f'/proc/{c.pid}/krox', os.O_WRONLY); os.write(f, s.encode()); os.close(f)
put(f'app nosy\nnetwork_allowed 0\nrule 0 {H}/\nrule 1 {H}/.\nrule 1 {H}/Doc/open\nrule 0 {H}/.own/no\n'); ok(not t(lambda: put('rule 2 /x\n')) and not t(lambda: put('rule 0 x\n')) and not t(lambda: put('app ' + 'n' * 60 + '\n')), 'nonsense is refused'); ok(info(c.pid)['app'].strip() == 'nosy', 'it has a name'); c.stdin.write('x'); c.stdin.flush()
for l in c.stdout:
    if l == 'waiting\n': break
    print(l, end=''); bad += l.startswith('FAIL')
ok(bool(select.select([rd], [], [], 2)[0]), 'the radar wakes who waits'); r = os.read(rd, 8192).decode().splitlines(); ok(any(l.split('\t')[1:] == ['nosy', 'files', H + '/Doc/a'] for l in r) and any(l.split('\t')[1:] == ['nosy', 'net', os.environ['TCP']] for l in r), 'the radar has file and call', len(r)); ok(t(lambda: open(H + '/Doc/a').read()), 'others are not touched')
put(f'rules 0\nnetwork_allowed 1\n'); c.stdin.write('x'); c.stdin.flush(); o = c.stdout.read(); print(o, end=''); bad += o.count('FAIL'); r = os.read(rd, 8192).decode(); ok('\tcall\t' + os.environ['TCP'] in r, 'a call that was let through is told')
for i in range(400): put_ = None; q = subprocess.Popen(['true'], stdin=subprocess.PIPE); t(lambda: os.write(os.open(f'/proc/{q.pid}/krox', os.O_WRONLY), f'app a\nrule 0 {H}/\n'.encode())); q.wait() if i % 1 == 0 else 0
d0 = dict(l.split(': ') for l in open('/proc/self/io').read().splitlines()); ok(int(d0['read_bytes']) >= 0 and d0['write_bytes'] == '0', 'io', d0['read_bytes']); print('bad:', bad); sys.exit(bad)
