#!/usr/bin/env python3
"""mkimg.py FOLDER OUT [INDEX] : packs a folder so that the Krox kernel can use its files where they lie.
INDEX: the part before the data, which is all that has to be in memory from the start."""
import hashlib, os, stat, struct, sys
src, out = sys.argv[1:3]; idx = sys.argv[3] if len(sys.argv) > 3 else None; recs = []; names = {}; blob = bytearray(); files = []; seen = {}
def name(s):
    b = os.fsencode(s) + b'\0'
    if b not in names: names[b] = len(blob); blob.extend(b)
    return names[b]
def add(path, parent, nm):
    s = os.lstat(path); k = (s.st_dev, s.st_ino); i = len(recs); m = s.st_mode
    if stat.S_ISREG(m) and s.st_nlink > 1 and k in seen: recs.append([parent, m, s.st_uid, s.st_gid, int(s.st_mtime), 0, None, name(nm), seen[k]]); return
    seen[k] = i; r = [parent, m, s.st_uid, s.st_gid, int(s.st_mtime), 0, None, name(nm), 0]; recs.append(r)
    if stat.S_ISREG(m): r[5] = s.st_size; r[6] = path
    elif stat.S_ISLNK(m): t = os.readlink(path); r[5] = len(os.fsencode(t)); r[6] = ('n', name(t))
    elif stat.S_ISDIR(m):
        for e in sorted(os.listdir(path)): add(os.path.join(path, e), i, e)
add(src, 0, '')
base = 32 + 56 * len(recs); data = (base + len(blob) + 4095) & ~4095; at = data
with open(out, 'wb') as f:
    f.write(b'KROXIMG2' + bytes(24)); body = []; same = {}; every = hashlib.sha256()
    for p, m, u, g, t, size, what, n, hard in recs:
        off = 0
        if isinstance(what, tuple): off = base + what[1]
        elif what and size:
            h = hashlib.sha256(open(what, 'rb').read()).digest()      # the same content lies there once
            if h in same: off = same[h]
            else: off = same[h] = at; body.append((what, at)); at = (at + size + 4095) & ~4095
        r = struct.pack('<IIIIQQQII', p, m, u, g, t, size, off, base + n, hard) + b'\0' * 8; f.write(r); every.update(r)
        if what and not isinstance(what, tuple) and size: every.update(h)
    f.write(blob); every.update(blob)
    for path, o in body: f.seek(o); f.write(open(path, 'rb').read())
    f.truncate(at); f.seek(8); f.write(struct.pack('<IIQ', len(recs), 0, at) + every.digest()[:8])
if idx:
    with open(out, 'rb') as f, open(idx, 'wb') as g: g.write(f.read(data))
print(len(recs), 'files', at >> 20, 'MB')
