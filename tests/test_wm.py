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
sh('xdotool key super+Up'); time.sleep(.3); n = geo(a); ok('maximize fills the work area', n == (0, 34+36, 1280, 720-34-68-36))
g = geo(a); sh(f'xdotool mousemove 200 52 click --repeat 2 --delay 60 1'); time.sleep(.3); ok('double click on the title restores', geo(a)[2] < 500)
drag(geo(a)[0]+90, geo(a)[1]-12, 0, 300); n = geo(a); ok('drag to the left edge halves', n[0] == 8 and abs(n[2]-624) < 3)
drag(200, 60, 600, 300); ok('pulling it off gives the old size back', geo(a)[2] < 500)
sh('xdotool keydown alt key Tab keyup alt'); time.sleep(.3); ok('Alt+Tab switches', act() == b)
sh('xdotool key super+Down'); time.sleep(.3); ok('minimize hides and focuses the next', '_NET_WM_STATE_HIDDEN' in state(b) and act() == a)
ig = d.create_resource_object('window', b).get_full_property(at('_NET_WM_ICON_GEOMETRY'), X.AnyPropertyType).value; sh(f'xdotool mousemove {ig[0]+ig[2]//2} {ig[1]+30} click 1'); time.sleep(.3); act() == b or sh(f'xdotool click 1'); time.sleep(.4); ok('the bar brings it back', act() == b and '_NET_WM_STATE_HIDDEN' not in state(b))
f = new('Fixed', 'fixed'); sh('xdotool key super+Up'); time.sleep(.2); ok('fixed size stays fixed', geo(f)[2:] == (300, 200))
g = geo(f); sh('xdotool key alt+F4'); ok('Alt+F4 closes', until(lambda: f not in lst())); time.sleep(.3)
p = new('Plain', 'plain'); ok('undecorated window has no frame', d.create_resource_object('window', p).get_full_property(at('_NET_FRAME_EXTENTS'), X.AnyPropertyType).value.tolist() == [0]*4)
u = new('Full', 'full'); ok('fullscreen covers the bar', geo(u) == (0, 0, 1280, 720)); shot('/tmp/wm-full.png')
ok('nothing of the bar is visible', sh("convert /tmp/wm-full.png -crop 1x1+30+700 txt:- | tail -1").find('336699') > 0)
sh('xdotool key alt+F4'); until(lambda: u not in lst())
def card(n): p = r.get_full_property(at(n), X.AnyPropertyType); return p.value[0] if p else None
sh(f'wmctrl -ic {p}'); until(lambda: p not in lst()); sh(f'wmctrl -ia {a}'); time.sleep(.3); drag(geo(a)[0]+90, geo(a)[1]-12, 0, 45); n = geo(a); ok('a corner gives the quarter', n[0] == 8 and abs(n[3] - (309-8-36-4)) < 4); drag(geo(a)[0]+90, geo(a)[1]-12, 600, 300)
sh('xdotool key super+m'); time.sleep(.5); ta, tb = geo(a), geo(b); ok('tiling: side by side, no overlap', card('_KROX_MODE') == 1 and (ta[0]+ta[2] <= tb[0] or tb[0]+tb[2] <= ta[0]) and abs(ta[3]-tb[3]) < 3)
c3 = new('Third'); time.sleep(.4); tc = geo(c3); ok('a third window finds its tile', tc[3] < ta[3] and geo(a)[2] > 300); sh('xdotool key super+shift+Left'); time.sleep(.4); ok('tiles swap by key', geo(c3)[3] > tc[3] or geo(c3)[0] < tc[0]); sh('xdotool key alt+F4'); until(lambda: c3 not in lst()); time.sleep(.3); ok('and close up again', abs(geo(a)[3]-geo(b)[3]) < 3)
sh('xdotool key super+m'); time.sleep(.6); f1 = act(); ok('zen: only this window, no bar', card('_KROX_MODE') == 2 and geo(f1) == (0, 0, 1280, 720)); sh('xdotool key super+m'); time.sleep(.6); ok('floating again, sizes are back', card('_KROX_MODE') == 0 and geo(a)[2] < 500 and geo(b)[2] < 500)
sh('xdotool key super+2'); time.sleep(.5); ok('the second desktop is empty', act() == 0); sh('xdotool key super+1'); time.sleep(.5); ok('and the first has its windows', act() in (a, b)); sh('xdotool key super+shift+3'); time.sleep(.5); m3 = f1 if act() != f1 else None; sh('xdotool key super+3'); time.sleep(.5); ok('a window goes along to another desktop', act() in (a, b)); g3 = act(); sh('xdotool key super+shift+1'); sh('xdotool key super+1'); time.sleep(.5)
dlg = new('Dialog', f'dialog:{a}'); sh(f'wmctrl -ia {a}'); time.sleep(.3); ok('dialog keeps the keyboard over its parent', act() == dlg)
h = new('Hang', 'hang'); sh('xdotool key alt+F4'); time.sleep(5.6); ok('hung window stays until asked again', h in lst()); shot('/tmp/wm-hung.png')
sh('xdotool key alt+F4'); ok('second close kills it', until(lambda: h not in lst()))
q = start(C + ['Dying']); dw = win('Dying'); g = geo(dw); sh(f'xdotool mousemove {g[0]+50} {g[1]-10} mousedown 1 mousemove {g[0]+90} {g[1]+20}'); q.kill(); time.sleep(.3); sh('xdotool mousemove 500 400 mouseup 1'); time.sleep(.3)
ok('window dying in mid drag does no harm', wm.poll() is None and dw not in lst())
ka = geo(a); os.kill(wm.pid, signal.SIGKILL); time.sleep(.4); wm = start([B + 'krox-wm']); ok('a killed manager loses no window', until(lambda: a in lst() and b in lst())); time.sleep(.4); ok('and puts it back where it was', all(abs(x - y) < 2 for x, y in zip(geo(a), ka)))
os.kill(bar.pid, signal.SIGKILL); time.sleep(.3); bar = start([B + 'krox-bar']); time.sleep(.7)
sh('xdotool key super'); time.sleep(.6); shot('/tmp/wm-menu.png'); sh('xdotool key Escape'); time.sleep(.2)
# zen: the bar goes, the mouse at the upper edge brings it back, one click leaves
def seen(n): return 'IsViewable' in sh(f'xwininfo -name {n} | grep "Map State"')
sh('xdotool mousemove 600 400'); sh(B + 'krox-do mode zen'); time.sleep(.8); ok('zen hides the bar and says how to leave', not seen('KroxBar') and seen('KroxNote')); shot('/tmp/wm-zen.png')
sh('xdotool mousemove 600 300 mousemove 600 0'); time.sleep(.5); ok('the mouse at the upper edge brings the bar back', seen('KroxBar')); sh('xdotool mousemove 600 300'); time.sleep(.5); ok('and it goes again', not seen('KroxBar'))
sh('xdotool mousemove 600 0'); time.sleep(.5); sh('xdotool mousemove 80 16 click 1'); time.sleep(.6); ok('one click on it leaves zen', card('_KROX_MODE') == 0 and seen('KroxBar')); sh('xdotool click 1'); time.sleep(.4); m1 = card('_KROX_MODE'); sh('xdotool click 1'); time.sleep(.4); ok('the button never leads into zen', m1 == 1 and card('_KROX_MODE') == 0)
# what a Windows installer leaves behind: every \ written four times, in a folder inside a folder
W = '/tmp/kh/.local/share/applications/wine/Programs/Firma/Zorlu'; os.makedirs(W, exist_ok=True); got = '/tmp/kh/got'; os.path.exists(got) and os.unlink(got)
open('/tmp/kh/yaz', 'w').write('#!/bin/sh\nfor a; do echo "$a"; done > /tmp/kh/got\n'); os.chmod('/tmp/kh/yaz', 0o755)
open(W + '/Zorlu Deneme.desktop', 'w').write('[Desktop Entry]\nName=Zorlu Deneme\nExec=env WINEPREFIX="/home/krox/.wine" /tmp/kh/yaz C:\\\\\\\\ProgramData\\\\\\\\Start\\\\ Menu\\\\\\\\Zorlu\\\\ Deneme.lnk\nType=Application\n')
sh('xdotool key alt+space'); time.sleep(.6); sh('xdotool type --delay 30 zorlu'); time.sleep(.5); shot('/tmp/wm-zorlu.png'); sh('xdotool key Return')
ok('the shortcut of an installed Windows program opens it', until(lambda: os.path.exists(got) and open(got).read() == 'C:\\ProgramData\\Start Menu\\Zorlu Deneme.lnk\n')); os.path.exists(got) and print(open(got).read())
for i in range(25): start(C + [f'W{i}'])
ok('25 more windows', until(lambda: len(lst()) >= 28)); shot('/tmp/wm-many.png')
ok('manager and bar alive', wm.poll() is None and bar.poll() is None)
for n in (wm, bar) + ((comp,) if COMP else ()): print(n.args[0].split('/')[-1], sh(f"grep -E 'Pss:' /proc/{n.pid}/smaps_rollup"))
if COMP: ok('animator alive', comp.poll() is None)
done()
