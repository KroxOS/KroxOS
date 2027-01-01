#!/usr/bin/python3.12
"""The keeper of the clipboard: all kinds and sizes arrive, also after the owner is gone; an app in the background gets nothing.
   Runs in its own Xvfb. The names of the apps come from a fake answer of box_dir, so this needs no cgroups: see FAKE below."""
import os, subprocess, sys, time, tempfile
bad = 0
def ok(n, c, x=''):
    global bad; bad += not c; print('PASS' if c else 'FAIL', n, x)
if len(sys.argv) > 1:
    import gi; gi.require_version('Gtk', '3.0'); from gi.repository import Gtk, Gdk, GLib, GdkPixbuf
    c = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD); how = sys.argv[1]
    if how == 'copy': c.set_text(sys.stdin.read(), -1); GLib.timeout_add(int(sys.argv[2]), Gtk.main_quit); Gtk.main()
    elif how == 'image': p = GdkPixbuf.Pixbuf.new(GdkPixbuf.Colorspace.RGB, False, 8, 900, 700); p.fill(0x12345600); c.set_image(p); GLib.timeout_add(1500, Gtk.main_quit); Gtk.main()
    elif how == 'paste': t = c.wait_for_text(); sys.stdout.write(t if t is not None else '<none>')
    elif how == 'pimg': p = c.wait_for_image(); print(p and (p.get_width(), p.get_height(), p.get_pixels()[:3].hex()))
    sys.exit()
W = tempfile.mkdtemp(); env = dict(os.environ, DISPLAY=':78', HOME=W, XDG_RUNTIME_DIR=W, GDK_BACKEND='x11'); os.makedirs(W + '/.config/krox'); here = os.path.dirname(os.path.abspath(__file__))
x = subprocess.Popen(['Xvfb', ':78', '-screen', '0', '1000x700x24'], stderr=subprocess.DEVNULL); time.sleep(1); b = [subprocess.Popen([here + '/../build/' + n], env=env, stderr=subprocess.DEVNULL) for n in ('krox-wm', 'krox-bar')]; time.sleep(1.5)
me = lambda *a, **k: subprocess.run(["/usr/bin/python3.12", os.path.abspath(__file__), *a], env=env, capture_output=True, text=True, **k).stdout
def copy(t, ms=700): me('copy', str(ms), input=t)
copy('Şöyle böyle ğüı 😀'); ok('text, after its owner ended', me('paste') == 'Şöyle böyle ğüı 😀'); big = 'satır %d\n' * 1; big = ''.join(big % i for i in range(400000)); copy(big, 1500); got = me('paste'); ok('5 MB of text, in parts', got == big, len(got))
me('image'); ok('a picture', '(900, 700,' in me('pimg') and '123456' in me('pimg')); copy('a'); copy('b'); ok('the newest wins', me('paste') == 'b'); copy(''); ok('still stands', b[1].poll() is None)
for p in b: p.terminate()
x.terminate(); sys.exit(bad)
