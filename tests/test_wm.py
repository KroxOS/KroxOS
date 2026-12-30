from lib import *
import signal
screen(71); C = [sys.executable, ROOT + '/tests/client.py']
from Xlib import display, X
d = display.Display(); r = d.screen().root; at = d.intern_atom
def lst():
    p = r.get_full_property(at('_NET_CLIENT_LIST'), X.AnyPropertyType); return list(p.value) if p else []
def act():
    p = r.get_full_property(at('_NET_ACTIVE_WINDOW'), X.AnyPropertyType); return p.value[0] if p and len(p.value) else 0
def geo(w):
    o = d.create_resource_object('window', w); g = o.get_geometry(); t = r.translate_coords(o, 0, 0); return (t.x, t.y, g.width, g.height)
def state(w): return [d.get_atom_name(a) for a in (d.create_resource_object('window', w).get_full_property(at('_NET_WM_STATE'), X.AnyPropertyType) or type('', (), {'value': []})).value]
def nm(w):
    p = d.create_resource_object('window', w).get_full_property(at('_NET_WM_NAME'), X.AnyPropertyType); return p.value.decode() if p else ''
def win(t): return until(lambda: next((w for w in lst() if nm(w) == t), None))
def new(t, *m): start(C + [t, *m]); w = win(t); time.sleep(.2); return w
def drag(x, y, X_, Y_): sh(f'xdotool mousemove {x} {y} mousedown 1 mousemove {x+20} {y+20} mousemove {X_} {Y_} sleep .1 mouseup 1'); time.sleep(.3)
os.environ.update(KROX_APPS=ROOT + '/image/files/usr/share/applications', KROX_ICONS=ROOT + '/image/files/usr/share/icons', HOME='/tmp/kh'); os.makedirs('/tmp/kh/Desktop', exist_ok=True)
COMP = '--comp' in sys.argv
if COMP: comp = start([B + 'krox-comp']); time.sleep(.5)
wm = start([B + 'krox-wm']); bar = start([B + 'krox-bar']); time.sleep(1)
a = new('Alpha'); ok('window is listed and focused', a and act() == a)
b = new('Beta şğı'); ok('new window takes focus', act() == b)
g = geo(a); sh(f'xdotool mousemove {g[0]+5} {g[1]+100} click 1'); time.sleep(.3); ok('click focuses', act() == a)
g = geo(a); drag(g[0]+100, g[1]-12, g[0]+200, g[1]+48); n = geo(a); ok('title bar moves', (n[0]-g[0], n[1]-g[1]) == (100, 60))
g = n; drag(g[0]+g[2]+2, g[1]+g[3]+2, g[0]+g[2]+82, g[1]+g[3]+52); n = geo(a); ok('corner resizes', (n[2]-g[2], n[3]-g[3]) == (80, 50))
sh('xdotool key super+Up'); time.sleep(.3); n = geo(a); ok('maximize fills the work area', n == (0, 30, 1280, 720-44-30))
g = geo(a); sh(f'xdotool mousemove 200 15 click --repeat 2 --delay 60 1'); time.sleep(.3); ok('double click on the title restores', geo(a)[2] < 500)
drag(geo(a)[0]+90, geo(a)[1]-12, 0, 300); n = geo(a); ok('drag to the left edge halves', n[0] == 4 and abs(n[2]-632) < 3)
drag(200, 18, 600, 300); ok('pulling it off gives the old size back', geo(a)[2] < 500)
sh('xdotool keydown alt key Tab keyup alt'); time.sleep(.3); ok('Alt+Tab switches', act() == b)
sh('xdotool key super+Down'); time.sleep(.3); ok('minimize hides and focuses the next', '_NET_WM_STATE_HIDDEN' in state(b) and act() == a)
sh('xdotool mousemove 540 700 click 1'); time.sleep(.4); ok('the bar brings it back', act() == b and '_NET_WM_STATE_HIDDEN' not in state(b))
f = new('Fixed', 'fixed'); sh('xdotool key super+Up'); time.sleep(.2); ok('fixed size stays fixed', geo(f)[2:] == (300, 200))
g = geo(f); sh('xdotool key alt+F4'); ok('Alt+F4 closes', until(lambda: f not in lst())); time.sleep(.3)
p = new('Plain', 'plain'); ok('undecorated window has no frame', d.create_resource_object('window', p).get_full_property(at('_NET_FRAME_EXTENTS'), X.AnyPropertyType).value.tolist() == [0]*4)
u = new('Full', 'full'); ok('fullscreen covers the bar', geo(u) == (0, 0, 1280, 720)); shot('/tmp/wm-full.png')
ok('nothing of the bar is visible', sh("convert /tmp/wm-full.png -crop 1x1+30+700 txt:- | tail -1").find('336699') > 0)
sh('xdotool key alt+F4'); until(lambda: u not in lst())
dlg = new('Dialog', f'dialog:{a}'); sh(f'wmctrl -ia {a}'); time.sleep(.3); ok('dialog keeps the keyboard over its parent', act() == dlg)
h = new('Hang', 'hang'); sh('xdotool key alt+F4'); time.sleep(5.6); ok('hung window stays until asked again', h in lst()); shot('/tmp/wm-hung.png')
sh('xdotool key alt+F4'); ok('second close kills it', until(lambda: h not in lst()))
q = start(C + ['Dying']); dw = win('Dying'); g = geo(dw); sh(f'xdotool mousemove {g[0]+50} {g[1]-10} mousedown 1 mousemove {g[0]+90} {g[1]+20}'); q.kill(); time.sleep(.3); sh('xdotool mousemove 500 400 mouseup 1'); time.sleep(.3)
ok('window dying in mid drag does no harm', wm.poll() is None and dw not in lst())
os.kill(wm.pid, signal.SIGKILL); time.sleep(.4); wm = start([B + 'krox-wm']); ok('a killed manager loses no window', until(lambda: a in lst() and b in lst()))
os.kill(bar.pid, signal.SIGKILL); time.sleep(.3); bar = start([B + 'krox-bar']); time.sleep(.7)
sh('xdotool key super'); time.sleep(.6); shot('/tmp/wm-menu.png'); sh('xdotool key Escape'); time.sleep(.2)
for i in range(25): start(C + [f'W{i}'])
ok('25 more windows', until(lambda: len(lst()) >= 28)); shot('/tmp/wm-many.png')
ok('manager and bar alive', wm.poll() is None and bar.poll() is None)
for n in (wm, bar) + ((comp,) if COMP else ()): print(n.args[0].split('/')[-1], sh(f"grep -E 'Pss:' /proc/{n.pid}/smaps_rollup"))
if COMP: ok('animator alive', comp.poll() is None)
done()
