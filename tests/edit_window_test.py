"""End-to-end check of editing with real key presses (German layout). Usage: see window_test.sh."""
import os, subprocess, sys, time
from wl_driver import Driver
out = sys.argv[1]; root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
doc = out + "/edit.md"; START = "# Title\n\nFirst para with **bold** text.\n\n- one [web](https://a.b)\n- two\n\n| A | B |\n| --- | ---: |\n| 1 | 2 |\n\nLast.\n"
open(doc, "w").write(START); os.chmod(doc, 0o640)
read = lambda path=doc: open(path, encoding="utf-8").read()
d = Driver(); d.keyboard(subprocess.run(["xkbcli", "compile-keymap", "--layout", "de"], capture_output=True, check=True).stdout)
p = subprocess.Popen([root + "/marko", "--foreground", doc]); time.sleep(0.5)
SHIFT, CTRL, ALT = 1, 4, 8
KEYS = dict(zip("1234567890", range(2, 12))) | dict(zip("qwertzuiopü", range(16, 27))) | dict(zip("asdfghjklöä", range(30, 41))) | dict(zip("yxcvbnm,.-", range(44, 54))) | {" ": 57, "\n": 28, "#": 43, "+": 27, "ß": 12}
SHIFTED = {"*": 27, ">": 86, "_": 53}
END, HOME, UP, DOWN, LEFT, RIGHT, BACK, DEL, ESC, TAB, ENTER = 107, 102, 103, 108, 105, 106, 14, 111, 1, 15, 28
def typed(s):
    for c in s: d.key(SHIFTED[c], SHIFT) if c in SHIFTED else d.key(KEYS[c.lower()], SHIFT if c.isupper() else 0)
def key(code, mods=0, times=1):
    for _ in range(times): d.key(code, mods)
def shot(name): time.sleep(0.2); d.shot(f"{out}/{name}.ppm")
results = []
def expect(name, ok, detail=""): results.append(ok); print(("ok   " if ok else "FAIL ") + name + ("" if ok else f"\n{detail}"), flush=True)
def saved(name, wanted):
    key(KEYS["s"], CTRL); time.sleep(0.15); got = read(); expect(name, got == wanted, f"wanted {wanted!r}\ngot    {got!r}")
def rss(): return int(next(l for l in open(f"/proc/{p.pid}/status") if l.startswith("VmRSS")).split()[1]) / 1024

shot("edit_start"); print(f"editing: {rss():.1f} MB")
key(HOME, CTRL); key(END); typed(" Größe"); text = START.replace("# Title", "# Title Größe")
time.sleep(1.9); expect("autosave after a pause", read() == text, read()); expect("file mode kept", os.stat(doc).st_mode & 0o777 == 0o640)
key(DOWN); key(END); typed("\nneu *hier* ok"); text = text.replace("text.\n", "text.\n\nneu *hier* ok\n"); saved("new paragraph with typed italics", text)
key(HOME); key(RIGHT, CTRL | SHIFT); key(KEYS["b"], CTRL | SHIFT); saved("bold shortcut on a selection", text.replace("neu", "**neu**")); shot("edit_bold")
key(KEYS["z"], CTRL); saved("undo", text); key(KEYS["y"], CTRL); saved("redo", text.replace("neu", "**neu**")); key(KEYS["z"], CTRL)
key(DOWN); key(END); typed("\nzwei"); text = text.replace("(https://a.b)\n", "(https://a.b)\n- zwei\n"); saved("new list item keeps its neighbour intact", text)
key(DOWN, 0, 2); typed("x"); time.sleep(.1); key(TAB); key(DOWN, ALT); typed("n"); key(TAB); typed("9")
got = (key(KEYS["s"], CTRL), time.sleep(.15), read())[2]; expect("table: type, tab, add row", "\n| --- | ---: |\n" in got and got.count("---") == 2 and "| n | 9 |" in got, got); shot("edit_table"); text = got
key(END, CTRL); key(13); typed("e"); saved("dead key gives é", text.replace("Last.", "Last.é")); text = read()  # key 13 is dead_acute
subprocess.run(["wl-copy", "--", "Zeile **a**\n\nZeile b"], timeout=5, check=True); time.sleep(.2); key(END, CTRL); typed("\n"); key(KEYS["v"], CTRL); time.sleep(.2)
text = text.replace("Last.é", "Last.é\n\nZeile **a**\n\nZeile b"); saved("paste from another program", text)
key(KEYS["h"], CTRL); typed("Zeile"); key(TAB); typed("Row"); shot("edit_replace"); key(ENTER); saved("replace one", text.replace("Zeile", "Row", 1)); key(ENTER); text = text.replace("Zeile", "Row"); saved("replace the next", text); key(ESC)
key(END, CTRL); typed("mine"); time.sleep(.2); open(doc, "w").write("other\n"); time.sleep(.4); shot("edit_conflict"); time.sleep(1.8)
expect("outside change is not overwritten", read() == "other\n", read()); key(ENTER); time.sleep(.3); expect("keep mine", read().endswith("mine\n"), read())
typed("X"); key(KEYS["q"], CTRL); shot("edit_unsaved"); expect("quitting asks first", p.poll() is None); before = read(); key(ESC); time.sleep(.1); expect("cancel keeps the window", p.poll() is None)
key(KEYS["q"], CTRL); key(ENTER)
try: code = p.wait(3)
except subprocess.TimeoutExpired: p.kill(); code = "timeout"
expect("save and quit", code == 0 and "mineX" in read(), f"{code} {read()!r}")
new = out + f"/new-{os.getpid()}.md"; p = subprocess.Popen([root + "/marko", "--foreground", new]); time.sleep(.5); typed("# Neu\ntext"); key(KEYS["s"], CTRL); time.sleep(.2); expect("new file", os.path.exists(new) and read(new) == "# Neu\n\ntext", os.path.exists(new) and read(new)); shot("edit_new")
key(KEYS["q"], CTRL); time.sleep(.3); expect("clean quit without a question", p.poll() == 0); p.poll() is None and p.kill()
latin = out + "/latin1.txt"; original = "Größe\n".encode("latin-1"); open(latin, "wb").write(original); p = subprocess.Popen([root + "/marko", "--foreground", latin]); time.sleep(.5); typed("x"); key(KEYS["s"], CTRL); time.sleep(.2); shot("edit_read_only")
expect("a file that saving could damage stays read-only", open(latin, "rb").read() == original); key(KEYS["q"], CTRL); time.sleep(.3); expect("read-only quits cleanly", p.poll() == 0); p.poll() is None and p.kill()
sys.exit(not all(results))
