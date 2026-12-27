"""End-to-end check of selecting with several clicks. Usage: see window_test.sh."""
from folder_app import *

LONG = "many words " * 30 + "end"  # wraps over several rows
TEXT = f"first words here\n\n{LONG}\n\nlast one\n"
make_notes(); write("clicks.md", TEXT)
p = start(folder + "/clicks.md"); X, FIRST, SECOND = 290, 123, 168
def clicks(count, x=X, y=FIRST):
    d.move(x, y)
    for _ in range(count): d.click(x, y); time.sleep(.05)
def replaced(name, wanted): typed("x"); key("s", CTRL); expect(name, wait_for(lambda: read("clicks.md") == wanted), read("clicks.md")); key("z", CTRL); key("s", CTRL); wait_for(lambda: read("clicks.md") == TEXT); time.sleep(.45)

clicks(2); replaced("a double click selects a word", TEXT.replace("first", "x"))
clicks(3); shot("triple"); replaced("a triple click selects the line", TEXT.replace("first words here", "x"))
clicks(3, y=SECOND); shot("triple_wrapped"); replaced("all of it, if it is wrapped", TEXT.replace(LONG, "x"))
clicks(1); clicks(1, X + 60); typed("x"); key("s", CTRL); time.sleep(.3); after = read("clicks.md"); expect("quick clicks in two places select nothing", len(after) == len(TEXT) + 1 and after.replace("x", "") == TEXT, after)
key("z", CTRL); key("s", CTRL); wait_for(lambda: read("clicks.md") == TEXT); time.sleep(.45)

def click_and_drag(count, x, y, to_x, to_y):  # the last click is held
    clicks(count - 1, x, y); d.move(x, y); d.button(1); time.sleep(.05); d.move((x + to_x) // 2, (y + to_y) // 2); d.move(to_x, to_y); time.sleep(.05); d.button(0); time.sleep(.1)
click_and_drag(2, 325, FIRST, 370, FIRST); replaced("dragging after a double click adds whole words", TEXT.replace("words here", "x"))
click_and_drag(2, 325, FIRST, 268, FIRST); replaced("also backwards", TEXT.replace("first words", "x"))
click_and_drag(3, X, FIRST, X, SECOND); shot("lines"); replaced("after a triple click whole lines", TEXT.replace("first words here\n\n" + LONG, "x"))

key("f", CTRL); time.sleep(.2); typed("many words end"); time.sleep(.2); shot("find")
subprocess.run(["wl-copy", "--", "nothing"], timeout=5, check=True)
def copied(): time.sleep(.1); key("c", CTRL); time.sleep(.2); return subprocess.run(["wl-paste", "-n"], capture_output=True, text=True, timeout=5).stdout
FIND_X, FIND_Y = 912, 100
clicks(2, FIND_X + 50, FIND_Y); got = copied(); expect("a double click selects a word in a field", got == "words", got); time.sleep(.45)
clicks(3, FIND_X + 50, FIND_Y); got = copied(); expect("a triple click all of it", got == "many words end", got); time.sleep(.45)
click_and_drag(1, FIND_X - 6, FIND_Y, FIND_X + 34, FIND_Y); got = copied(); expect("dragging selects characters", got.startswith("many") and got != "many words end", got); time.sleep(.45)
click_and_drag(2, FIND_X + 10, FIND_Y, FIND_X + 50, FIND_Y); got = copied(); expect("or words after a double click", got == "many words", got); time.sleep(.45)
clicks(1, FIND_X - 1, FIND_Y); typed("so "); clicks(3, FIND_X + 50, FIND_Y); got = copied(); expect("a click places the caret", got == "so many words end", got); time.sleep(.45)
typed("a very long query that does not fit into the field at all because it goes on and on and on and on and on and on and on and on and on and on and on and on and on and on end"); time.sleep(.2); shot("long"); clicks(2, FIND_X + 60, FIND_Y); shot("long_word"); got = copied(); expect("long text stays where it is when clicked", got in ("on", "and"), got)
d.key(ESC); expect("clean exit", stop(p))
sys.exit(not all(results))
