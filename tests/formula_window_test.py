"""End-to-end check of clicking and editing formulas. Usage: see window_test.sh."""
from folder_app import *

TEXT = "top $xxxxxxxx$ and words\n\n$$\nyyyyyyyy\n$$\n\nlast\n"
make_notes(); write("math.md", TEXT)
def saved(): key("s", CTRL); time.sleep(.3); return read("math.md")
def clipboard(): return subprocess.run(["wl-paste", "-n"], capture_output=True, text=True, timeout=5).stdout
X, INLINE, BLOCK, LAST = 330, 123, 172, 600

p = start(folder); click(80, row(3)); expect_tabs("the page is open", "math.md"); shot("set")
click(X, INLINE); shot("inline"); typed("a"); expect("a click shows the source, the caret behind the dollar sign", saved() == TEXT.replace("$xx", "$axx"), read("math.md"))
key("z", CTRL); expect("undone", saved() == TEXT, read("math.md"))
click(X + 200, LAST); shot("left"); expect("looking changes nothing", saved() == TEXT, read("math.md"))
key("a", CTRL); key("c", CTRL); time.sleep(.3); copied = clipboard(); expect("formulas are copied as written", "$xxxxxxxx$" in copied and "$$\nyyyyyyyy\n$$" in copied, copied)
click(X + 200, LAST); d.key(103); d.key(103); shot("block_keys")
click(X + 200, LAST); click(WINDOW_WIDTH // 2, BLOCK); shot("block"); typed("b"); expect("a displayed formula too, the caret on its first line", saved() == TEXT.replace("$$\nyy", "$$\nbyy"), read("math.md"))
expect("quits", stop(p))
sys.exit(0 if all(results) else 1)
