"""End-to-end check of the marks for what differs from the last commit. Usage: see window_test.sh."""
from folder_app import *

F3 = 61
ADDED, MODIFIED, DELETED = (0x21, 0x88, 0xD9), (0xE6, 0x9F, 0x00), (0xD5, 0x5E, 0x00)
BAR_X, TEXT_RIGHT = 235, 1004  # beside the text, which makes room for the outline
BAR_X_ALONE = 251  # without headings there is no outline
os.environ.update(GIT_CONFIG_GLOBAL="/dev/null", GIT_CONFIG_NOSYSTEM="1", GIT_AUTHOR_NAME="Test", GIT_AUTHOR_EMAIL="test@example.com", GIT_COMMITTER_NAME="Test", GIT_COMMITTER_EMAIL="test@example.com")
def git(*arguments): return subprocess.run(["git", "-C", folder, *arguments], capture_output=True, text=True, check=True).stdout
def pixels(name):
    shot(name); header, body = open(f"{out}/{name}.ppm", "rb").read().split(b" 255\n", 1); width = int(header.split()[1])
    return lambda x, y: tuple(body[(y * width + x) * 3:(y * width + x) * 3 + 3])
def bars(name, x=BAR_X):  # the colours beside the text, from top to bottom, with the rows where they begin and end
    at, found = pixels(name), []
    for y in range(80, 720):
        color = at(x, y)
        if color not in (ADDED, MODIFIED, DELETED): continue
        if found and found[-1][0] == color and y - found[-1][2] <= (4 if color == MODIFIED else 1): found[-1][2] = y
        else: found.append([color, y, y])
    return found
def colors(found): return [f[0] for f in found]

COMMITTED = "# Alpha\n\nfirst paragraph\n\nsecond paragraph\n\nthird paragraph\n\n- one\n- two\n- three\n\n```\ncode a\ncode b\ncode c\n```\n\nend\n"
CHANGED = COMMITTED.replace("first", "1st").replace("third paragraph\n\n", "").replace("- two\n", "- two\n- new\n").replace("code b", "code B")
make_notes(); write("alpha.md", COMMITTED); git("init", "-q"); git("add", "."); git("commit", "-qm", "start"); write("alpha.md", CHANGED)
p = start(folder); click(80, row(1)); time.sleep(.4)
found = bars("marks"); expect("a mark for each change", colors(found) == [MODIFIED, DELETED, ADDED, MODIFIED], found)
at = pixels("marks"); solid = lambda f: all(at(BAR_X, y) == f[0] for y in range(f[1], f[2] + 1)); expect("only edits are dashed", [solid(f) for f in found] == [False, True, True, False])
middle = lambda f: (f[1] + f[2]) // 2
click(BAR_X, middle(found[0])); shot("peek"); click(BAR_X, middle(found[0])); expect("a second click closes the window", colors(bars("closed")) == colors(found))
click(BAR_X, middle(found[1])); shot("peek_deleted"); d.key(ESC)
click(BAR_X, middle(found[0])); d.key(F3, ALT); shot("peek_next"); d.key(F3, ALT | SHIFT); d.key(F3, ALT | SHIFT); shot("peek_last"); d.key(ESC)
# In the window, from the right: close, revert, next, previous
click(BAR_X, middle(found[1])); popup_y = middle(found[1]) + 6 + 17
click(TEXT_RIGHT - 4 - 26 - 13, popup_y); shot("reverted_one"); key("s", CTRL)
expect("one change is reverted", wait_for(lambda: read("alpha.md") == CHANGED.replace("second paragraph\n\n", "second paragraph\n\nthird paragraph\n\n")), read("alpha.md"))
expect("its mark disappears", colors(bars("three_left")) == [MODIFIED, ADDED, MODIFIED], bars("three_left"))
key("z", CTRL); expect("and can be undone", colors(bars("undone")) == [MODIFIED, DELETED, ADDED, MODIFIED])
click(WINDOW_WIDTH // 2, 200); d.key(107, CTRL); typed("x"); time.sleep(.1); now = bars("typing"); expect("typing is compared before it is saved", len(now) == 5 and "endx" not in read("alpha.md"), now)
key("s", CTRL); time.sleep(.3); time.sleep(.6)
AMBER, GREEN = (0xD2, 0x99, 0x22), (0x3F, 0xB9, 0x50)
def letter(index, color):  # of a row in the sidebar
    at = pixels("letter"); return any(at(x, y) == color for x in range(195, 215) for y in range(row(index) - 10, row(index) + 10))
def tinted(index):  # the name of a folder with changes in it
    at = pixels("folder"); return any(at(x, y)[0] - at(x, y)[2] > 80 for x in range(30, 60) for y in range(row(index) - 10, row(index) + 10))
expect("a changed file has its letter", wait_for(lambda: letter(1, AMBER)))
git("commit", "-qam", "all"); expect("which a commit elsewhere removes", wait_for(lambda: not letter(1, AMBER)))
expect("changes in a closed folder are noticed", not tinted(0) and (write("sub/gamma.md", "changed\n"), wait_for(lambda: tinted(0)))[1])
git("checkout", "-q", "--", "sub"); expect("and also when they are gone", wait_for(lambda: not tinted(0)))
git("rm", "-q", "--cached", "beta.md"); git("commit", "-qm", "forget"); expect("a file that git forgets", wait_for(lambda: letter(2, GREEN)))
git("reset", "-q", "--soft", "HEAD~1"); git("reset", "-q"); expect("and knows again", wait_for(lambda: not letter(2, GREEN)))
write("beta.md", "# Beta\n"); time.sleep(1); expect("a commit removes the marks", wait_for(lambda: bars("committed") == []), bars("committed"))
click(80, row(2)); time.sleep(.4); expect("another file has its own", colors(bars("beta")) == [DELETED], bars("beta"))
write("long.md", "".join(f"line {i}\n\n" for i in range(200))); git("add", "."); git("commit", "-qm", "long"); write("long.md", read("long.md").replace("line 100\n", "line 100 " + "changed words " * 40 + "\n")); time.sleep(.8)
click(80, row(3)); time.sleep(.5); expect("the scrollbar shows changes elsewhere", colors(bars("scrollbar", WINDOW_WIDTH - 11)) == [MODIFIED], bars("scrollbar", WINDOW_WIDTH - 11))
d.key(F3, ALT); time.sleep(.6); shot("scrolled"); d.key(ESC); time.sleep(.2); expect("going to it scrolls there", colors(bars("at_change", BAR_X_ALONE)) == [MODIFIED], bars("at_change", BAR_X_ALONE))
toggle_theme(); d.key(F3, ALT); time.sleep(.4); shot("dark")
write("new.md", "new\n"); time.sleep(.6); click(80, row(4)); time.sleep(.4); expect("a file that was never committed has no marks", bars("untracked", BAR_X_ALONE) == [])
sys.exit(not all(results) or not stop(p))
