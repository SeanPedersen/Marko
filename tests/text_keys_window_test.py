"""End-to-end check of the usual text keys, in documents and in one-line fields. Usage: see window_test.sh."""
from folder_app import *

HOME, END, UP, INSERT, DELETE = 102, 107, 103, 110, 111
TEXT = "one two\n\nthree four\n\nfive six\n"
make_notes(); write("keys.md", TEXT)
p = start(folder + "/keys.md")
def clipboard(): time.sleep(.1); return subprocess.run(["wl-paste", "-n"], capture_output=True, text=True, timeout=5).stdout
def set_clipboard(text): subprocess.run(["wl-copy", "--", text], timeout=5, check=True); time.sleep(.2)
def saved(name, wanted): key("s", CTRL); expect(name, wait_for(lambda: read("keys.md") == wanted), read("keys.md"))
def undone(): key("z", CTRL); key("s", CTRL); wait_for(lambda: read("keys.md") == TEXT)

d.key(HOME, CTRL); d.key(DOWN, CTRL); typed("x"); saved("Ctrl+Down goes to the end of the paragraph", TEXT.replace("two", "twox")); undone()
d.key(HOME, CTRL); d.key(DOWN, CTRL); d.key(DOWN, CTRL); typed("x"); saved("and then to that of the next", TEXT.replace("four", "fourx")); undone()
d.key(UP, CTRL); d.key(UP, CTRL); typed("x"); saved("Ctrl+Up goes back by their starts", "x" + TEXT); undone()
d.key(HOME, CTRL); d.key(DOWN, CTRL | SHIFT); d.key(INSERT, CTRL); got = clipboard(); expect("Ctrl+Insert copies", got == "one two", got)
d.key(DELETE, SHIFT); key("s", CTRL); expect("Shift+Delete cuts", wait_for(lambda: "one two" not in read("keys.md")) and read("keys.md").strip() == "three four\n\nfive six", read("keys.md")); got = clipboard(); expect("onto the clipboard", got == "one two", got)
d.key(INSERT, SHIFT); key("s", CTRL); expect("Shift+Insert pastes", wait_for(lambda: "one two" in read("keys.md")), read("keys.md"))

before = read("keys.md"); key("f", CTRL); typed("three four"); d.key(HOME); d.key(RIGHT, CTRL | SHIFT); key("c", CTRL); got = clipboard(); expect("by words in a field", got == "three", got)
d.key(RIGHT); key("c", CTRL); got = clipboard(); expect("copying nothing keeps the clipboard", got == "three", got)
d.key(DELETE, CTRL); key("a", CTRL); d.key(INSERT, CTRL); got = clipboard(); expect("deleting a word forward", got == "three", got)
key("z", CTRL); key("a", CTRL); key("c", CTRL); got = clipboard(); expect("undo in a field", got == "three four", got)
d.key(UP); typed("x"); d.key(DOWN); typed("y"); key("a", CTRL); key("c", CTRL); got = clipboard(); expect("up and down stay in the field", got == "xthree foury", got)
d.key(ESC); key("s", CTRL); time.sleep(.3); expect("the document did not change meanwhile", read("keys.md") == before, read("keys.md"))
expect("clean exit", stop(p))
sys.exit(not all(results))
