"""The window comes back in the size it was closed with, and maximized if it was. Usage: window_size_test.py OUTPUT_DIR (run through window_test.sh)."""
import os, re, subprocess, sys, time
from wl_driver import Driver
out = sys.argv[1]; root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
doc = out + "/size.md"; open(doc, "w").write("# Size\n")
session = os.environ["XDG_STATE_HOME"] + "/marko/session"; os.makedirs(os.path.dirname(session), exist_ok=True)
CTRL, KEY_Q, SCREEN = 4, 16, (1280, 720)
d = Driver(); d.keyboard(subprocess.run(["xkbcli", "compile-keymap", "--layout", "us"], capture_output=True, check=True).stdout)
results = []
def expect(name, ok, seen): results.append(ok); print(("ok   " if ok else "FAIL ") + name + ("" if ok else f": {seen}"), flush=True)
def saved(): return tuple(int(re.search(rf"^window-{key}\t(\d+)$", open(session).read(), re.M)[1]) for key in ("width", "height", "maximized"))
def save(width, height, maximized): open(session, "w").write(f"window-width\t{width}\nwindow-height\t{height}\nwindow-maximized\t{maximized}\n")
def start(): p = subprocess.Popen([root + "/marko", "--foreground", doc]); time.sleep(.8); return p
def stop(p): d.key(KEY_Q, CTRL); expect("clean exit", p.wait(3) == 0, p.returncode)
def box(name):
    """Left, top, right and bottom of the window: everything that is not the black desktop."""
    time.sleep(.4); d.move(640, 360); d.shot(f"{out}/{name}.ppm"); w, h = SCREEN; px = open(f"{out}/{name}.ppm", "rb").read()[-w * h * 3:]
    rows = [px[y * w * 3:(y + 1) * w * 3] for y in range(h)]; used = [y for y in range(h) if any(rows[y])]
    row = rows[(used[0] + used[-1]) // 2]; columns = [x for x in range(w) if any(row[x * 3:x * 3 + 3])]
    return columns[0], used[0], columns[-1] + 1, used[-1] + 1
def size(b): return b[2] - b[0], b[3] - b[1]
def click_maximize(b): d.click(b[2] - 50, b[1] + 20)

save(900, 500, 0); p = start(); b = box("opened"); expect("opens in the saved size", size(b) == (900, 500), b)
d.move(b[2] - 2, b[3] - 2); d.button(1)
for step in (20, 40, 60, 80, 100): d.move(b[2] - 2 - step, b[3] - 2 - step); time.sleep(.05)
d.button(0); resized = size(box("resized")); expect("can be resized", 780 <= resized[0] <= 820 and 380 <= resized[1] <= 420, resized)
expect("resizing writes nothing", saved() == (900, 500, 0), saved())
stop(p); expect("the new size is saved", saved() == (*resized, 0), (saved(), resized))

p = start(); b = box("again"); expect("and restored", size(b) == resized, b)
click_maximize(b); b = box("maximized"); expect("maximizes", size(b) == SCREEN, b)
stop(p); expect("maximized is saved with the size from before", saved() == (*resized, 1), saved())

p = start(); b = box("maximized_again"); expect("opens maximized", size(b) == SCREEN, b)
click_maximize(b); b = box("restored"); expect("and goes back to the size from before", size(b) == resized, b)
stop(p); expect("which is saved", saved() == (*resized, 0), saved())
sys.exit(not all(results))
