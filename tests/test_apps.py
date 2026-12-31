from lib import *
screen(73); H = tempfile.mkdtemp(); os.environ.update(KROX_LANG='en', HOME=H, XDG_DATA_HOME=H + '/.local/share', GTK_A11Y='none'); D = H + '/Downloads'; os.makedirs(D + '/klasör')
open(D + '/not ığ.txt', 'w').write('merhaba'); open(D + '/b.txt', 'w').write('b'); subprocess.run(['zip', '-q', 'app.zip', 'b.txt'], cwd=D); open(D + '/bad.zip', 'w').write('nope'); os.system(f"convert -size 60x40 xc:red '{D}/pic.png'")
start([B + 'krox-wm']); start([B + 'krox-bar']); time.sleep(.6); f = start([B + 'krox-files', D]); ok('Files opens', until(lambda: 'Downloads' in sh('wmctrl -l'))); time.sleep(1); shot('/tmp/files.png')
def key(*k): sh('xdotool key --delay 60 ' + ' '.join(k)); time.sleep(.5)
def pick(n): # click the row, folders first, then names as the app sorts them
    l = sorted(os.listdir(D), key=lambda f: (not os.path.isdir(D + '/' + f), f))
    g = sh("wmctrl -lG | grep Downloads").split(); y = int(sh(f"xwininfo -id {g[0]} | awk '/Absolute upper-left Y/{{print $4}}'")); sh(f"xdotool mousemove 500 {y + 93 + 34 * l.index(n)} click 1"); time.sleep(.4);
pick('b.txt'); key('ctrl+c'); key('ctrl+v'); ok('copy next to itself gets a new name', until(lambda: os.path.exists(D + '/b (2).txt')))
key('F2'); sh('xdotool key ctrl+a'); sh("xdotool type 'yeni.txt'"); key('Return'); ok('rename', until(lambda: 'yeni.txt' in os.listdir(D)))
time.sleep(.5); key('Delete'); ok('delete goes to the Trash', until(lambda: os.listdir(H + '/.local/share/Trash/files') == ['yeni.txt']))
key('ctrl+shift+n'); key('Return'); ok('new folder', until(lambda: os.path.isdir(D + '/New folder')))
time.sleep(.5); pick('app.zip'); key('Return'); ok('zip extracts into its own folder', until(lambda: os.path.exists(D + '/app/b.txt'))); time.sleep(.5); shot('/tmp/files2.png')
key('ctrl+l'); sh("xdotool type '/yok'"); key('Return'); ok('a wrong path is explained', until(lambda: 'no such folder' in sh('wmctrl -l'))); key('Return')
ok('Files still runs', f.poll() is None)
t = start([B + 'krox-term', '--keep', '-e', 'echo "Merhaba krox ığüşöç"; ls --color /']); ok('Terminal opens', until(lambda: 'Terminal' in sh('wmctrl -l'))); time.sleep(1); shot('/tmp/term.png'); key('Return'); ok('Enter closes a finished one', until(lambda: t.poll() is not None))
s = start([B + 'krox-settings', 'about']); ok('Settings opens without network or sound', until(lambda: 'Settings' in sh('wmctrl -l'))); time.sleep(1.2); shot('/tmp/set.png'); ok('Settings still runs', s.poll() is None)
s.kill(); s = start([B + 'krox-settings', 'keyboard']); time.sleep(1.2); shot('/tmp/set2.png')
shutil.rmtree(H, ignore_errors=True); done()
