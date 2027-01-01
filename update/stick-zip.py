#!/usr/bin/env python3
"""KroxOS-1.3-USB.zip yapar: bilgisayardaki kroxos-0.4.iso + yanindaki ek.tar.gz.
Kullanim: python3 paket-yap.py [ISO]      Sadece kendi klasorune yazar."""
import glob, hashlib, json, os, struct, sys, tarfile, zipfile
here = os.path.dirname(os.path.abspath(__file__)); home = os.path.expanduser('~')
OUT = os.path.join(here, 'KroxOS-1.3-USB.zip')
iso = sys.argv[1] if len(sys.argv) > 1 else None
if not iso:
    c = [p for d in (here, home + '/İndirilenler', home + '/Downloads', home) for k in ('', '/*', '/*/*') for p in glob.glob(d + k + '/[kK]rox[oO][sS]*.iso')]
    c = [p for p in c if os.path.getsize(p) == 2577518592]; iso = c[0] if c else None
if not iso: sys.exit('kroxos-0.4.iso bulunamadi. Yerini ver: python3 paket-yap.py /yol/kroxos-0.4.iso')
if os.statvfs(here).f_bavail * os.statvfs(here).f_frsize < 2300 << 20: sys.exit('Yer yok: 2,3 GB bos yer lazim.')
print('ISO:', iso); f = open(iso, 'rb'); want = json.load(open(os.path.join(here, 'liste.json')))
s = 16                                                       # the Joliet tree has the real long names
while True:
    f.seek(s * 2048); v = f.read(2048)
    if v[1:6] != b'CD001' or v[0] == 255: sys.exit('Bu ISO beklenen ISO degil.')
    if v[0] == 2 and v[88:91] in (b'%/@', b'%/C', b'%/E'): break
    s += 1
where = {}
def walk(lba, size, path):
    f.seek(lba * 2048); d = f.read(size); i = 0
    while i < size:
        n = d[i]
        if not n: i = (i // 2048 + 1) * 2048; continue
        r = d[i:i + n]; i += n; a, z = struct.unpack_from('<I', r, 2)[0], struct.unpack_from('<I', r, 10)[0]; q = r[33:33 + r[32]]
        if q in (b'\0', b'\1'): continue
        p = path + q.decode('utf-16-be').split(';')[0]
        if r[25] & 2: walk(a, z, p + '/')
        else: where[p] = (a, z)
walk(struct.unpack_from('<I', v, 158)[0], struct.unpack_from('<I', v, 166)[0], '')
t = tarfile.open(os.path.join(here, 'ek.tar.gz')); ek = {m.name[2:] if m.name.startswith('./') else m.name: m for m in t.getmembers() if m.isfile()}
total = sum(x[1] for x in want.values()); done = 0; tmp = OUT + '.yarim'
with zipfile.ZipFile(tmp, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for name in sorted(want, key=lambda n: (n.count('/'), n)):
        sha, size = want[name]; h = hashlib.sha256(); i = zipfile.ZipInfo(name, (2027, 1, 1, 18, 0, 0)); i.compress_type = zipfile.ZIP_DEFLATED; i.external_attr = 0o644 << 16; i.file_size = size; [setattr(i, k, 9) for k in ('_compresslevel', 'compress_level') if k in zipfile.ZipInfo.__slots__]
        if name in ek: src = t.extractfile(ek[name])
        elif name in where and where[name][1] == size: f.seek(where[name][0] * 2048); src = f
        else: sys.exit('Eksik dosya: ' + name)
        left = size
        with z.open(i, 'w') as o:
            while left:
                b = src.read(min(left, 1 << 20))
                if not b: sys.exit('ISO yarim kalmis: ' + name)
                h.update(b); o.write(b); left -= len(b); done += len(b); print('\r  %%%d ' % (done * 100 // total), end='', flush=True)
        if h.hexdigest() != sha: os.unlink(tmp); sys.exit('\nDosya bozuk: ' + name)
n = os.path.getsize(tmp)
if n >= 2 << 30: sys.exit('\nZip GitHub sinirini asti.')
h = hashlib.sha256()
with open(tmp, 'rb') as g:
    while b := g.read(1 << 22): h.update(b)
os.replace(tmp, OUT); p = os.path.join(here, 'aciklama.md'); m = open(p, encoding='utf-8').read(); a = m.index('SHA-256: `') + 10; open(p, 'w', encoding='utf-8').write(m[:a] + h.hexdigest() + m[a + 64:])
print('\nHazir:', OUT, '(%d MB)' % (n >> 20)); print('SHA-256:', h.hexdigest(), '(aciklama.md icine yazildi)')
