"""A window that misbehaves on purpose: client.py TITLE [hang|fixed|plain|full|dialog:WID]"""
import sys, time
from Xlib import X, display, Xatom, Xutil
d = display.Display(); s = d.screen(); mode = sys.argv[2] if len(sys.argv) > 2 else ''
w = s.root.create_window(0, 0, 300, 200, 0, s.root_depth, X.InputOutput, X.CopyFromParent, background_pixel=0x336699, event_mask=X.KeyPressMask | X.StructureNotifyMask)
w.set_wm_name(sys.argv[1].encode('ascii','ignore').decode()); w.change_property(d.intern_atom('_NET_WM_NAME'), d.intern_atom('UTF8_STRING'), 8, sys.argv[1].encode())
D, P = d.intern_atom('WM_DELETE_WINDOW'), d.intern_atom('_NET_WM_PING')
w.set_wm_protocols([D, P])
if mode == 'fixed': w.set_wm_normal_hints(flags=Xutil.PMinSize | Xutil.PMaxSize, min_width=300, min_height=200, max_width=300, max_height=200)
if mode == 'plain': w.change_property(d.intern_atom('_MOTIF_WM_HINTS'), d.intern_atom('_MOTIF_WM_HINTS'), 32, [2, 0, 0, 0, 0])
if mode == 'full': w.change_property(d.intern_atom('_NET_WM_STATE'), Xatom.ATOM, 32, [d.intern_atom('_NET_WM_STATE_FULLSCREEN')])
if mode.startswith('dialog:'): w.set_wm_transient_for(d.create_resource_object('window', int(mode[7:])))
w.map(); d.sync()
if mode == 'hang': time.sleep(600)
while True:
    e = d.next_event()
    if e.type == X.ClientMessage:
        if e.data[1][0] == D: break
        if e.data[1][0] == P: e.window = s.root; s.root.send_event(e, event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask); d.flush()
