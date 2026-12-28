"""End-to-end check of the context menu of text and of editing links. Usage: see window_test.sh."""
from folder_app import *

TEXT = "needle **bold** words\n\nsee [alpha](alpha.md) here\n\n```\ncode line\n```\n\nlast\n"
BOARD = "---\nkanban-plugin: board\n---\n\n## Todo\n\n- [ ] first card\n"
make_notes(); write("text.md", TEXT); write("kanban.md", BOARD); open(folder + "/latin.txt", "wb").write("Größe hier\n".encode("latin-1"))
def saved(name="text.md"): key("s", CTRL); time.sleep(.3); return read(name)
def clipboard(): return subprocess.run(["wl-paste", "-n"], capture_output=True, text=True, timeout=5).stdout
def copy(text): subprocess.run(["wl-copy", "--", text], check=True, timeout=5); time.sleep(.5)
def select(y, x0, x1): d.move(x0, y); d.button(1); d.move((x0 + x1) // 2, y); time.sleep(.05); d.move(x1, y); d.button(0); time.sleep(.45)
def right(x, y): click(x, y, RIGHT_BUTTON); menu.at = (x, y)
menu.at = (0, 0)
def button(i): x, y = menu.at; click(x + 5 + 40 * i + 20, y + 5 + 17)  # of the row of formats
def item(i, lines=0, formats=True): x, y = menu.at; click(x + 60, y + 5 + (43 if formats else 0) + 28 * i + 9 * lines + 14)
ONE, TWO, CODE, LAST, X = 123, 169, 230, 291, 260

copy("https://example.com/x"); p = start(folder); click(80, row(6)); expect_tabs("the page is open", "text.md")
select(ONE, X - 2, X + 54); right(X + 20, ONE); shot("menu"); button(0); expect("bold", saved().startswith("**needle"), read("text.md"))
right(X + 20, ONE); shot("menu_bold"); button(0); expect("and back", saved() == TEXT, read("text.md"))
right(X + 20, ONE); item(1); expect("copy", clipboard() == "needle", clipboard()); expect("the selection stays", saved() == TEXT)
right(X + 20, ONE); item(0); expect("cut", saved().startswith("**bold**") or saved().startswith(" **bold**"), read("text.md")); key("z", CTRL); expect("undone", saved() == TEXT, read("text.md"))
copy("https://example.com/x"); select(ONE, X - 2, X + 54); right(X + 20, ONE); button(4); shot("link"); d.key(ENTER); expect("a link to the copied address", saved().startswith("[needle](https://example.com/x) **bold**"), read("text.md"))
key("z", CTRL); select(ONE, X - 2, X + 54); key("v", CTRL); shot("pasted_link"); expect("an address pasted over text links it", saved().startswith("[needle](https://example.com/x) **bold**"), read("text.md"))
right(X + 20, ONE); shot("menu_link"); d.key(ESC); d.key(RIGHT)
right(X + 20, ONE); shot("menu_on_link"); item(2, 0, False); typed("beta.md"); d.key(ENTER); expect("edit the address", saved().startswith("[needle](beta.md) **bold**"), read("text.md"))
right(X + 20, ONE); item(4, 0, False); expect("remove the link", saved() == TEXT, read("text.md"))
right(X + 60, TWO); item(1, 0, False); expect_tabs("open in a new tab", "text.md", "alpha.md"); key("w", CTRL); time.sleep(.4)
key("a", CTRL); d.key(RIGHT); click(X + 300, ONE); d.key(LEFT); key("k", CTRL); shot("link_word"); typed("alpha.md"); click(80, 600); expect("a click elsewhere cancels", saved() == TEXT, read("text.md"))
click(X + 300, ONE); d.key(LEFT); key("k", CTRL); typed("alpha.md"); d.key(ENTER); expect("Ctrl+K links the word at the caret", "[words](alpha.md)\n" in saved(), read("text.md")); key("z", CTRL)

right(X + 300, LAST); shot("menu_caret"); copy("pasted"); d.key(ESC); right(X + 300, LAST); item(0, 0, False); expect("paste where it was clicked", "lastpasted" in saved(), read("text.md")); key("z", CTRL)
select(CODE, X + 16, X + 60); right(X + 30, CODE); shot("menu_code"); d.key(ESC); key("k", CTRL); shot("no_link"); expect("no links in code", saved() == TEXT, read("text.md"))
select(ONE, X - 2, X + 54); right(X + 20, ONE); item(3, 1); time.sleep(.6); shot("search"); d.key(ESC)
click(80, row(4)); time.sleep(.3); select(ONE, X - 2, X + 50); right(X + 20, ONE); shot("read_only"); item(0, 0, False); expect("copy from a read-only file", "Größe".startswith(clipboard()) and clipboard(), clipboard())

click(80, row(3)); time.sleep(.3); click(530, 160); key("a", CTRL); right(530, 160); shot("card"); button(0); d.key(ENTER, CTRL); expect("a card while it is edited", "- [ ] **first card**\n" in saved("kanban.md"), read("kanban.md"))
click(530, 160); key("a", CTRL); right(530, 160); button(4); typed("alpha.md"); shot("card_link"); d.key(ENTER); d.key(ENTER, CTRL); expect("and links in it", "(alpha.md)" in saved("kanban.md"), read("kanban.md"))
expect("clean exit", stop(p))
sys.exit(not all(results))
