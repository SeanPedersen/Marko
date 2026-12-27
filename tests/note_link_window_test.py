"""End-to-end check of links to notes: suggestions while typing, creating missing notes, paths from the top of a folder. Usage: see window_test.sh."""
from folder_app import *

def line(i): return 123 + round(45.45 * i)
def saved(name, wanted): key("s", CTRL); return wait_for(lambda: exists(name) and read(name) == wanted)
def brackets(): [d.key(KEYS["8"], 0x80) for _ in range(2)]  # AltGr+8 on a German keyboard
make_notes(); write("sub/deep/top.md", "[from the top](/beta)\n\n[[Brand New]]\n\n[[sub/more/Other]]\n\n[[../outside]]\n"); write("links.md", "")
p = start(folder + "/links.md"); X = 270

brackets(); time.sleep(.3); shot("all"); typed("gam"); time.sleep(.3); shot("filtered"); d.key(ENTER)
expect("Enter takes the suggestion", saved("links.md", "[[gamma]]"), read("links.md"))
typed(" "); brackets(); typed("a"); time.sleep(.2); d.key(DOWN); d.key(TAB); first = read("links.md") if saved("links.md", "") else read("links.md")
expect("so does Tab, after choosing with the arrow keys", first.startswith("[[gamma]] [[") and first.endswith("]]") and "[[alpha]]" not in first, first)
d.key(ENTER); brackets(); typed("al"); d.key(ESC); time.sleep(.2); shot("dismissed"); d.key(ENTER); typed("x"); key("s", CTRL); time.sleep(.3)
expect("Escape dismisses the list and Enter is Enter again", "[[al\n" in read("links.md") and read("links.md").endswith("x"), read("links.md"))
expect("quits", stop(p))

p = start(folder); click(80, row(0)); click(80, row(1)); click(80, row(2)); expect_tabs("the page is open", "sub/deep/top.md"); shot("page")
click(X, line(0)); expect_tabs("a path from the top of the folder", "beta.md"); d.key(LEFT, ALT); time.sleep(.6)
click(X, line(1)); shot("question"); d.key(ESC); time.sleep(.2); expect("nothing is created without asking", not exists("sub/deep/Brand New.md")); expect_tabs("and the page stays", "sub/deep/top.md")
click(X, line(1)); d.key(ENTER); expect("a missing note is created beside the page", wait_for(lambda: exists("sub/deep/Brand New.md")) and read("sub/deep/Brand New.md") == "# Brand New\n\n", os.listdir(folder + "/sub/deep"))
expect_tabs("and opened", "sub/deep/Brand New.md"); shot("created"); d.key(LEFT, ALT); time.sleep(.6)
click(X, line(2)); d.key(ENTER); expect("with folders, if the link names them", wait_for(lambda: exists("sub/more/Other.md")), os.listdir(folder + "/sub")); d.key(LEFT, ALT); time.sleep(.6)
click(X, line(3)); time.sleep(.5); expect("but never outside of the folder", not os.path.exists(out + "/outside.md") and not os.path.exists(folder + "/sub/outside.md"))
expect("clean exit", stop(p))
sys.exit(not all(results))
