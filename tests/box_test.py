"""Tries to get around the limits of our kernel (kernel/box.c). Runs inside Krox, as a normal user: python3 box_test.py"""
import ctypes, errno, mmap, os, select, signal, socket, sys, threading, time
libc = ctypes.CDLL(None, use_errno=True); bad = 0
def ok(c, w, x=''):
    global bad; bad += not c; print('PASS' if c else 'FAIL', w, x, flush=True)
def info(p): return {k: int(v) for k, v in (l.split() for l in open(f'/proc/{p}/krox') if len(l.split()) == 2 and l.split()[1].isdigit())}
def put(p, t):
    try:
        f = os.open(f'/proc/{p}/krox', os.O_WRONLY)
        try: os.write(f, t.encode())
        finally: os.close(f)
        return 0
    except OSError as e: return e.errno
shm = mmap.mmap(-1, 4096); cell = (ctypes.c_long * 64).from_buffer(shm)
def child(f):
    p = os.fork()
    if not p:
        try: f()
        except BaseException as e: print('child:', repr(e), flush=True); os._exit(9)
        os._exit(0)
    return p
def end(p): 
    try: os.kill(p, 9)
    except OSError: pass
    return os.waitpid(p, 0)[1]
def cpu(p): v = open(f'/proc/{p}/stat').read().rsplit(')', 1)[1].split(); return (int(v[11]) + int(v[12])) / 100
def until(f, t=5):
    e = time.time() + t
    while time.time() < e:
        if f(): return True
        time.sleep(.01)
    return False
def clear(): 
    for i in range(64): cell[i] = 0

# ---- frozen: threads, sleepers, timers, pipes, signals
def busy():
    def a():
        while True: cell[0] += 1
    def b():
        while True: time.sleep(.001); cell[1] += 1
    def c():
        r, w = os.pipe()
        while True: select.select([r], [], [], .002); cell[2] += 1
    signal.signal(signal.SIGALRM, lambda *_: cell.__setitem__(3, cell[3] + 1)); signal.signal(signal.SIGTERM, lambda *_: cell.__setitem__(4, 1)); signal.setitimer(signal.ITIMER_REAL, .01, .01)
    for f in (a, b, c): threading.Thread(target=f, daemon=True).start()
    while True: time.sleep(.01)
clear(); p = child(busy); time.sleep(.7); before = list(cell[:4]); ok(all(before), 'threads, timers and signals work', before)
e = put(p, 'frozen 1'); time.sleep(.1); a, t = list(cell[:4]), cpu(p); os.kill(p, signal.SIGTERM); time.sleep(1.5)
ok(not e and list(cell[:4]) == a and not cell[4], 'frozen: nothing in it moves, not even a signal handler', (a, list(cell[:5]))); ok(cpu(p) - t < .011, 'frozen: no processor time', cpu(p) - t); ok(info(p)['threads_ready'] == 0, 'frozen: no thread is ready')
ok(open(f'/proc/{p}/stat').read().rsplit(')', 1)[1].split()[0] == 'T', 'ps shows T'); put(p, 'frozen 0'); ok(until(lambda: cell[4]) and until(lambda: cell[0] > a[0] and cell[1] > a[1] and cell[2] > a[2] and cell[3] > a[3]), 'thawed: all go on, the signal arrives')
for i in range(200): put(p, 'frozen %d' % (i & 1 ^ 1)); time.sleep(.0005 * (i % 5))
put(p, 'frozen 0'); a = cell[0]; ok(until(lambda: cell[0] > a), 'frozen and thawed 200 times'); put(p, 'frozen 1'); t = time.time(); s = end(p); ok(os.WIFSIGNALED(s) and time.time() - t < 1, 'killed while frozen', round(time.time() - t, 3))
# ---- children are born inside
def forks():
    while not cell[0]: time.sleep(.01)
    for i in range(4):
        if not os.fork():
            os.setsid()
            while True: cell[8 + i] += 1
    while True: time.sleep(1)
clear(); p = child(forks); put(p, 'cpu_quota_percent 20'); cell[0] = 1; ok(until(lambda: info(p)['processes'] == 5), 'four children are in the box'); a, t = info(p)['cpu_ms'], time.time(); time.sleep(3); r = (info(p)['cpu_ms'] - a) / (time.time() - t) / 10
ok(15 < r < 22, 'four busy children with sessions of their own share 20%', round(r, 1)); put(p, 'frozen 1'); time.sleep(.05); a = list(cell[8:12]); time.sleep(.5); ok(a == list(cell[8:12]), 'and freeze together'); kids = [int(x) for x in os.listdir('/proc') if x.isdigit() and info(x)['box'] == info(p)['box']]
for k in kids:
    if k != p: os.kill(k, 9)
end(p)
# ---- long work inside the kernel counts too
def kernelwork():
    z = os.open('/dev/zero', os.O_RDONLY); b = bytearray(1 << 20)
    while True: os.readv(z, [b])
p = child(kernelwork); put(p, 'cpu_quota_percent 15'); a, t = cpu(p), time.time(); time.sleep(3); r = (cpu(p) - a) / (time.time() - t) * 100; ok(r < 19, 'work inside the kernel counts', round(r, 1)); end(p)
# ---- nobody in a box can open it
def rebel():
    cell[0] = put('self', 'max_memory_bytes 0'); cell[1] = put(os.getppid(), 'frozen 0'); cell[2] = put('self', 'network_allowed 1'); cell[3] = 1; time.sleep(9)
clear(); 
def wait_rebel():
    while not cell[5]: time.sleep(.01)
    rebel()
p = child(wait_rebel); put(p, 'max_memory_bytes %d\nnetwork_allowed 0' % (64 << 20)); cell[5] = 1; until(lambda: cell[3]); ok(list(cell[:3]) == [errno.EPERM] * 3, 'a program in a box cannot change limits', list(cell[:3])); i = info(p); ok(i['max_memory_bytes'] == 64 << 20 and i['network_allowed'] == 0, 'they stand'); end(p)
e = put(1, 'frozen 1'); ok(e in (errno.EPERM, errno.EACCES), 'the first program is out of reach', e); ok(put('self', 'nonsense 1') == errno.EINVAL and put('self', 'frozen 7') == errno.EINVAL and put('self', 'max_memory_bytes 99999999999999999999999') == errno.EINVAL and put('self', 'cpu_quota_percent -3') == errno.EINVAL, 'nonsense is refused'); ok(info('self')['box'] == 0, 'and makes no box')
try: open('/proc/1/comm', 'w').write('x'); ok(False, 'a normal user has no power over others')
except OSError as e: ok(e.errno == errno.EACCES, 'a normal user has no power over others')
# ---- memory: by page faults, by files, by fork
def faults():
    m = mmap.mmap(-1, 400 << 20, flags=mmap.MAP_PRIVATE | mmap.MAP_ANONYMOUS | 0x4000)
    for i in range(0, 400 << 20, 4096): m[i] = 1; cell[0] = i
free = lambda: int([l for l in open('/proc/meminfo') if l.startswith('MemFree')][0].split()[1]) // 1024
def held(f):
    def g():
        while not cell[5]: time.sleep(.01)
        f()
    return g
clear(); f0 = free(); p = child(held(faults)); put(p, 'max_memory_bytes %d' % (50 << 20)); cell[5] = 1; s = os.waitpid(p, 0)[1]; ok(os.WIFSIGNALED(s) and s & 127 == 9 and 36 << 20 < cell[0] < 50 << 20, 'reserved memory: ends at the limit', cell[0] >> 20)
def files():
    try:
        b = b'x' * (1 << 20)
        with open('/tmp/w/big', 'wb', 0) as f:
            for i in range(200):
                k = f.write(b)
                if k < len(b): f.write(b)
                cell[0] = i + 1
    except OSError as e: cell[1] = e.errno
    time.sleep(9)
clear(); p = child(held(files)); put(p, 'max_memory_bytes %d' % (50 << 20)); cell[5] = 1; until(lambda: cell[1], 20); ok(cell[1] == errno.ENOSPC and 30 < os.path.getsize('/tmp/w/big') >> 20 <= 50, 'files in memory count', (os.path.getsize('/tmp/w/big') >> 20, cell[1])); b0 = info(p)['memory_bytes']; os.unlink('/tmp/w/big'); ok(b0 - info(p)['memory_bytes'] > 30 << 20, 'and are given back', info(p)['memory_bytes'] >> 20); end(p)
def family():
    for i in range(3):
        if not os.fork():
            m = bytearray(24 << 20); cell[10 + i] = 1; time.sleep(9); os._exit(0)
        time.sleep(.3)
    time.sleep(9)
def rough():
    for i in range(3):
        if not os.fork(): m = mmap.mmap(-1, 60 << 20, flags=mmap.MAP_PRIVATE | mmap.MAP_ANONYMOUS | 0x4000); [m.__setitem__(k, 1) for k in range(0, 24 << 20, 4096)]; cell[10 + i] = 1; time.sleep(9); os._exit(0)
        time.sleep(.4)
    cell[20] = 1; time.sleep(9)
clear(); p = child(held(rough)); put(p, 'max_memory_bytes %d' % (60 << 20)); cell[5] = 1; until(lambda: cell[20], 20); i = info(p); ok(i['memory_kills'] >= 1 and i['memory_bytes'] <= 60 << 20, 'three children share the limit, one of them ends', (i['memory_kills'], i['memory_bytes'] >> 20, list(cell[10:13]))); ok(os.getpid() and info('self')['box'] == 0, 'nobody outside was touched')
for k in [int(x) for x in os.listdir('/proc') if x.isdigit() and info(x)['box'] == i['box']]:
    if k != p: os.kill(k, 9)
end(p); time.sleep(.3); ok(abs(free() - f0) < 6, 'all memory came back', (f0, free()))
# a program that already runs
def grown():
    cell[9] = 1; b = bytearray(80 << 20); cell[0] = 1
    while not cell[1]: time.sleep(.01)
    try: c = bytearray(60 << 20); cell[2] = 1
    except MemoryError: cell[2] = 2
    del b
    try: c = bytearray(60 << 20); cell[3] = 1
    except MemoryError: cell[3] = 2
    time.sleep(9)
clear(); p = child(grown); until(lambda: cell[0], 20); ok(put(p, 'max_memory_bytes %d' % (40 << 20)) == errno.EBUSY, 'a limit below what it holds is refused'); u = info(p)['memory_bytes'] >> 20; ok(80 <= u < 100, 'what it took before is counted', u); ok(put(p, 'max_memory_bytes %d' % (110 << 20)) == 0, 'one above holds'); cell[1] = 1; until(lambda: cell[3]); ok(list(cell[2:4]) == [2, 1], 'MemoryError first, and room again after giving back', list(cell[2:4])); end(p)
# ---- network: an open connection
dns = [l.split()[1] for l in open('/etc/resolv.conf') if l.startswith('nameserver')]; srv = os.environ.get('TCP')
if srv:
    h, q = srv.split(':')
    def online():
        s = socket.create_connection((h, int(q)), 5); s.sendall(b'hello\n'); cell[0] = len(s.recv(10)); 
        while not cell[1]: time.sleep(.01)
        try: s.settimeout(4); d = s.recv(10); cell[2] = 1000 + len(d)
        except OSError as e: cell[2] = e.errno or 999
        try: s.sendall(b'x' * 10); cell[3] = 1
        except OSError as e: cell[3] = 1000 + (e.errno or 0)
        try: socket.create_connection((h, int(q)), 3); cell[4] = 1
        except OSError as e: cell[4] = 1000 + (e.errno or 0)
        time.sleep(9)
    clear(); p = child(online); ok(until(lambda: cell[0]), 'connected', cell[0]); put(p, 'network_allowed 0'); cell[1] = 1; until(lambda: cell[4]); ok(cell[2] == 100 and cell[3] != 1 and cell[4] == 1101, 'the open connection is cut, no new one', list(cell[2:5])); put(p, 'network_allowed 1'); end(p)
    s = socket.create_connection((h, int(q)), 5); s.sendall(b'hello\n'); ok(s.recv(10), 'others are online'); s.close()
# ---- many boxes one after another, and all numbers at once
n = 0
for i in range(400): p = child(lambda: time.sleep(9)); n += put(p, 'cpu_quota_percent 50\nmax_memory_bytes 90000000') != 0; end(p)
ok(n == 0, '400 boxes one after another', n)
for turn in range(2):
    f1 = free(); ps = [child(lambda: time.sleep(20)) for i in range(260)]; r = [put(p, 'cpu_quota_percent 50') for p in ps]; ok(r.count(0) == 255 and r[-1] == errno.ENOMEM, '255 at once, the next is refused', r.count(0)); a = put(ps[-1], 'join %d' % ps[0]); ok(a == 0 and info(ps[0])['processes'] == 2, 'joining'); [os.kill(p, 9) for p in ps]; [os.waitpid(p, 0) for p in ps]; time.sleep(.3)
ok(abs(free() - f1) < 2, 'a second round leaves nothing behind (the first keeps stacks for later)', (f0, f1, free()))
print('bad:', bad); sys.exit(bad != 0)
