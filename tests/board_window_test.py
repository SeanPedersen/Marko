"""End-to-end check of Kanban boards. Usage: see window_test.sh."""
from folder_app import *

BOARD = "---\nkanban-plugin: board\n---\n\n## Todo\n\n- [ ] first\n- [ ] see [[Alpha]]\n- [x] third\n\n## Doing\n\n- [ ] one\n\n## Done\n\n\n%% kanban:settings\n{\"kanban-plugin\":\"board\"}\n%%\n"
COLUMNS = [244, 536, 828]  # their left edges beside the sidebar, and the height of the first cards
CARDS = [160, 201, 242]
def saved(): key("s", CTRL); time.sleep(.3); return read("board.md")
def drag(x0, y0, x1, y1, name=None):
    d.move(x0, y0); time.sleep(.1); d.button(1); time.sleep(.05)
    for step in range(1, 6): d.move(x0 + (x1 - x0) * step // 5, y0 + (y1 - y0) * step // 5); time.sleep(.03)
    if name: shot(name)
    d.button(0); time.sleep(.3)

make_notes(); write("board.md", BOARD)
p = start(folder); click(80, row(3)); shot("board"); expect("showing a board changes nothing", saved() == BOARD)
click(COLUMNS[0] + 18, CARDS[0]); typed("x"); expect("a card is edited where it was clicked", "- [ ] xfirst\n" in saved(), read("board.md"))
key("z", CTRL); expect("undo inside the card", saved() == BOARD, read("board.md"))
typed("bad"); d.key(ESC); expect("Escape drops the edit", saved() == BOARD, read("board.md"))
click(COLUMNS[0] + 18, CARDS[0]); typed("y"); click(COLUMNS[1] + 18, CARDS[0]); typed("z"); d.key(ENTER, CTRL); text = saved(); expect("clicking another card keeps the edit", "- [ ] yfirst\n" in text and "- [ ] zone\n" in text, text)
key("z", CTRL); key("z", CTRL); expect("undo on the board", saved() == BOARD, read("board.md"))

drag(COLUMNS[0] + 100, CARDS[0], COLUMNS[1] + 100, CARDS[0] + 30, "dragging"); expect("drag to another column", "## Doing\n\n- [ ] one\n- [ ] first\n" in saved(), read("board.md")); shot("dropped"); key("z", CTRL)
drag(COLUMNS[0] + 100, CARDS[0], COLUMNS[0] + 100, CARDS[2] + 30); expect("drag within a column", "- [ ] see [[Alpha]]\n- [x] third\n- [ ] first\n" in saved(), read("board.md")); key("z", CTRL)
drag(COLUMNS[0] + 100, CARDS[0], COLUMNS[0] + 110, CARDS[0] + 8); expect("dropping in place changes nothing", saved() == BOARD, read("board.md"))
drag(COLUMNS[0] + 100, CARDS[0], COLUMNS[2] + 100, 160); expect("drag to an empty column", "## Done\n\n- [ ] first\n" in saved(), read("board.md")); key("z", CTRL)

click(COLUMNS[1] + 100, 202); typed("new card"); shot("adding"); d.key(ENTER); expect("add a card", "- [ ] one\n- [ ] new card\n" in saved(), read("board.md"))
click(COLUMNS[1] + 18, 115); typed("top"); click(700, 600); expect("add on top, by clicking elsewhere", "- [ ] top\n- [ ] one\n" in saved(), read("board.md"))
click(COLUMNS[1] + 100, 284); typed("no"); d.key(ESC); expect("Escape adds nothing", "no\n" not in saved(), read("board.md")); key("z", CTRL); key("z", CTRL)
click(1180, 121); typed("later"); d.key(ENTER); expect("add a column", "## Done\n\n\n## later\n\n" in saved(), read("board.md")); shot("column"); key("z", CTRL); expect("and undo it", saved() == BOARD, read("board.md"))
click(COLUMNS[0] + 240, 115); expect("collapse", '"list-collapse":[true,false,false]' in saved(), read("board.md")); shot("collapsed"); click(COLUMNS[0] + 240, 115); key("z", CTRL); key("z", CTRL)
click(COLUMNS[0] + 262, 115); shot("question"); d.key(ENTER); time.sleep(.2); expect("Enter keeps the column", "## Todo" in saved())
click(COLUMNS[0] + 262, 115); click((WINDOW_WIDTH - 430) // 2 + 16 + 80 + 40, 285 + 150 - 31); expect("delete a column", "## Todo" not in saved() and "## Doing" in read("board.md"), read("board.md")); key("z", CTRL); expect("and undo it", saved() == BOARD, read("board.md"))
d.move(COLUMNS[0] + 100, CARDS[0]); shot("hover"); click(COLUMNS[0] + 256, 158); click((WINDOW_WIDTH - 430) // 2 + 16 + 80 + 40, 285 + 150 - 31); expect("delete a card", "first" not in saved() and "third" in read("board.md"), read("board.md")); key("z", CTRL)

d.move(COLUMNS[0] + 100, CARDS[0]); time.sleep(.1); click(COLUMNS[0] + 234, 158); shot("details_empty"); typed("details"); d.key(ENTER); typed("more"); time.sleep(2.2)
text = read("board.md"); expect("details are saved while typing, in Marko's format", "- [ ] first\n---\ndetails\n\nmore\n- [ ] see" in text and "\nmarko-kanban-plugin: board\n" in text and '{"marko-kanban-plugin"' in text, text); shot("details")
d.key(ESC); time.sleep(.2); shot("preview"); text = saved(); click(COLUMNS[0] + 60, 188); typed("a "); click(20, 600); expect("the preview opens them, a click outside closes", "---\na details\n" in saved(), read("board.md"))
click(COLUMNS[0] + 18, CARDS[0]); typed("x"); d.key(ENTER, CTRL); expect("the title is edited without them", "- [ ] xfirst\n---\na details\n\nmore\n" in saved(), read("board.md"))

click(COLUMNS[0] + 60, 226); expect_tabs("a wiki link opens its note", "alpha.md"); d.key(LEFT, ALT); time.sleep(.3); expect_tabs("and back", "board.md")
d.move(COLUMNS[0] + 60, 226); click(COLUMNS[0] + 60, 226, MIDDLE_BUTTON); expect_tabs("middle click opens a tab", "board.md", "alpha.md"); key("w", CTRL); time.sleep(.5); expect_tabs("back on the board", "board.md")
before = saved(); click(998, 56); shot("text"); typed("t"); expect("the board can be edited as text", saved() != before and "t" in read("board.md")[:60], read("board.md")); key("z", CTRL); click(990, 56); shot("again"); expect("and shown again", saved() == before, read("board.md"))
click(COLUMNS[0] + 18, CARDS[0]); typed("q"); key("w", CTRL); time.sleep(.5); expect("closing the tab keeps an open card", "- [ ] qxfirst\n" in read("board.md"), read("board.md")); shot("home")
expect("clean exit", stop(p))
sys.exit(not all(results))
