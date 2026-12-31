"""test_boot.py ISO DISK: starts a test image (with a serial shell) twice and checks the promises."""
import hashlib
from lib import ok, done
from vm import *
iso, disk = sys.argv[1:3]
def sha(): return hashlib.sha256(open(disk, 'rb').read()).hexdigest()
before = sha(); D = ['-drive', f'file={disk},format=raw,if=none,id=v', '-device', 'virtio-blk,drive=v']
for name, kw in (('BIOS disc', {}), ('UEFI Secure Boot stick', dict(uefi=True, usb=True))):
    if len(sys.argv) > 3 and sys.argv[3] not in name: continue
    t = name.split()[0].lower(); v = VM(iso, D, tag='tb-' + t, **kw)
    ok(f'{name}: starts', v.login(600))
    for i in range(40):
        if 'krox-bar' in v.sh('pgrep -a krox-bar'): break
        time.sleep(3)
    time.sleep(60); v.shot(f'/tmp/boot-{t}.png')
    used = int(re.findall(r'used=(\d+)', v.sh("echo used=$(free -m | awk '/Mem/{print $2-$7}')"))[-1]); ok(f'{name}: {used} MB used, under 600', used < 600)
    if kw: ok(f'{name}: Secure Boot is on', 'SB=1' in v.sh("sudo dmesg | grep -qi 'secure boot enabled' && echo SB=1"))
    ok(f'{name}: internal disk is locked', 'RO=1' in v.sh('echo RO=$(cat /sys/block/vda/ro)')); v.sh('sudo dd if=/dev/zero of=/dev/vda bs=1M count=1 conv=fsync; sudo dd if=/dev/zero of=/dev/vda1 bs=1M count=1 conv=fsync')
    ok(f'{name}: nothing failed', 'F=0' in v.sh('echo F=$(systemctl --failed --no-legend | wc -l)')); print(v.sh('systemctl --failed --no-pager --no-legend'))
    ok(f'{name}: name lookup is set up', 'nameserver' in v.sh('cat /etc/resolv.conf'))
    print(v.sh('systemd-analyze | head -1'))
    v.sh('systemctl poweroff', 3); e = time.time() + 90
    while v.p.poll() is None and time.time() < e: time.sleep(1)
    ok(f'{name}: shuts down', v.p.poll() is not None); v.kill()
ok('the internal disk did not change by one bit', sha() == before); done()
