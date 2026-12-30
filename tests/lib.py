import os, subprocess, sys, time, atexit, shutil, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
B = ROOT + '/build/'
procs = []; bad = []
def start(cmd, **k):
    p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=open('/tmp/kanka-test.log', 'a'), **k); procs.append(p); return p
def stop():
    for p in reversed(procs):
        if p.poll() is None: p.kill()
atexit.register(stop)
def screen(n, size='1280x720x24'):
    os.environ['DISPLAY'] = f':{n}'; os.environ['LC_ALL'] = 'C.UTF-8'; os.environ['PATH'] = B + ':' + os.environ['PATH']
    start(['Xvfb', f':{n}', '-screen', '0', size, '-nolisten', 'tcp']); time.sleep(1)
def sh(c): return subprocess.run(c, shell=True, capture_output=True, text=True).stdout.strip()
def until(f, t=8):
    e = time.time() + t
    while time.time() < e:
        try:
            v = f()
            if v: return v
        except Exception: pass
        time.sleep(.1)
    return None
def ok(name, v):
    print(('PASS ' if v else 'FAIL ') + name, flush=True)
    if not v: bad.append(name)
def shot(p): sh(f'import -window root {p}')
def done(): sys.exit(1 if bad else 0)
