"""What the folder tests share: a marko window on a folder of notes, driven with a German keyboard."""
import os, shutil, subprocess, sys, time
from wl_driver import Driver

out = sys.argv[1]; root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
folder, session = out + "/notes", out + "/state/marko/session"
SHIFT, CTRL, ALT = 1, 4, 8
KEYS = dict(zip("1234567890", range(2, 12))) | dict(zip("qwertzuiopü", range(16, 27))) | dict(zip("asdfghjklöä", range(30, 41))) | dict(zip("yxcvbnm,.-", range(44, 54))) | {" ": 57}
LEFT, RIGHT, DOWN, BACK, ESC, TAB, ENTER = 105, 106, 108, 14, 1, 15, 28
LEFT_BUTTON, RIGHT_BUTTON, MIDDLE_BUTTON = 0x110, 0x111, 0x112
WINDOW_X, WINDOW_WIDTH = 0, 1280  # as wide as the output
d = Driver(); d.keyboard(subprocess.run(["xkbcli", "compile-keymap", "--layout", "de"], capture_output=True, check=True).stdout)
results = []

def make_notes():
    shutil.rmtree(folder, ignore_errors=True); os.makedirs(folder + "/sub/deep")
    write("alpha.md", "# Alpha\n\nneedle one\n"); write("beta.md", "# Beta\n\n[to alpha](alpha.md)\n\n## Part\n"); write("sub/gamma.md", "# Gamma\n\nneedle needle\n"); write("photo.xyz", "?"); write(".hidden.md", "x")
def write(name, text): open(f"{folder}/{name}", "w").write(text)
def read(name): return open(f"{folder}/{name}").read()
def exists(name): return os.path.exists(f"{folder}/{name}")
def key(character, mods=0): d.key(KEYS[character], mods)
def typed(text):
    for c in text: d.key(KEYS[c.lower()], SHIFT if c.isupper() else 0)
def start(*arguments): process = subprocess.Popen([root + "/marko", "--foreground", *arguments]); time.sleep(.6); return process
def stop(process):
    key("q", CTRL)
    try: return process.wait(3) == 0
    except subprocess.TimeoutExpired: process.kill(); return False
def shot(name): time.sleep(.2); d.shot(f"{out}/{name}.ppm")
def toggle_theme(): click(WINDOW_WIDTH - 120, 20); d.move(WINDOW_X + WINDOW_WIDTH // 2, 20)  # its button in the title bar, then away from it
def click(x, y, button=LEFT_BUTTON): d.move(WINDOW_X + x, y); time.sleep(.05); d.click(WINDOW_X + x, y, button); time.sleep(.42)  # longer than a double click
def row(index): return 40 + 36 + 25 * index + 12
def menu(x, y, item, lines_above, name=None):  # chooses an item by its position in the context menu
    click(x, y, RIGHT_BUTTON)
    if name: shot(name)
    click(x + 30, y + 5 + 28 * item + 9 * lines_above + 14)
def session_text(): return open(session).read()
def tabs(): return [os.path.relpath(l.split("\t")[-1], folder) for l in session_text().splitlines() if l.startswith("tab")] if os.path.exists(session) else []
def wait_for(condition, seconds=3):
    end = time.monotonic() + seconds
    while not condition() and time.monotonic() < end: time.sleep(.05)
    return condition()
def expect_tabs(name, *wanted): expect(name, wait_for(lambda: tabs() == list(wanted)), f"wanted {wanted}, got {tabs()}")  # the session is saved with a delay
def expect(name, ok, detail=""): results.append(ok); print(("ok   " if ok else "FAIL ") + name + ("" if ok else f"\n{detail}"), flush=True)
