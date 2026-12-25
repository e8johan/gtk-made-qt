# GTK 3 through GObject introspection (PyGObject), as GIMP's Python
# plug-ins use it: our typelibs over libgtk-made-qt.so
import sys
import gi
gi.require_version('Gtk', '3.0'); gi.require_version('Gdk', '3.0')
from gi.repository import Gtk, Gdk, GdkPixbuf, GLib

fails = 0
def check(cond, what):
    global fails
    if not cond:
        print("FAIL:", what); fails += 1

w = Gtk.Window(title="pygobject on gtk-made-qt")
box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
w.add(box)
check(isinstance(box, Gtk.Orientable), "GtkBox implements GtkOrientable")
clicked = []
b = Gtk.Button.new_with_mnemonic("_Hello")
b.connect("clicked", lambda *a: clicked.append(1))
box.pack_start(b, False, False, 0)
e = Gtk.Entry(); e.set_text("text"); box.pack_start(e, False, False, 0)
check(e.get_text() == "text", "entry text")
sp = Gtk.SpinButton.new_with_range(0, 100, 1); sp.set_value(42); box.pack_start(sp, False, False, 0)
check(sp.get_value_as_int() == 42, "spin value")
m = Gtk.ListStore(str, int); m.append(["a", 1]); m.append(["b", 2])
tv = Gtk.TreeView(model=m)
tv.append_column(Gtk.TreeViewColumn("n", Gtk.CellRendererText(), text=0))
box.pack_start(tv, True, True, 0)
check(m.iter_n_children(None) == 2 and m[1][0] == "b", "list store rows")
w.show_all()
mn, nat = w.get_preferred_size()
check(mn.width > 0 and mn.height > 0, "preferred size")
# a style context is a GtkStyleContext with GTK's property getter
ctx = b.get_style_context()
check(isinstance(ctx, Gtk.StyleContext), "style context type")
col = ctx.get_property('color', Gtk.StateFlags.NORMAL)
check(isinstance(col, Gdk.RGBA), "style context color property")
check(ctx.get_color(Gtk.StateFlags.NORMAL).alpha > 0, "style context color")
pb = GdkPixbuf.Pixbuf.new(GdkPixbuf.Colorspace.RGB, True, 8, 16, 16); pb.fill(0xff0000ff)
check(pb.get_width() == 16 and bytes(pb.get_pixels()[:4]) == b'\xff\x00\x00\xff', "pixbuf")
check(Gdk.RGBA(1, 0, 0, 1).to_string() == "rgb(255,0,0)", "rgba")
check(Gtk.get_major_version() == 3, "major version")
w.connect("destroy", Gtk.main_quit)
GLib.timeout_add(300, lambda: (b.clicked(), w.destroy()))
Gtk.main()
check(clicked == [1], "clicked signal")
print("pygobject: %d failures" % fails)
sys.exit(1 if fails else 0)
