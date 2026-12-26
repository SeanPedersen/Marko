"""End-to-end check of new, long and externally changed Kanban boards. Usage: see window_test.sh."""
from folder_app import *

def board(columns): return "---\nmarko-kanban-plugin: board\n---\n" + "".join(f"\n\n\n## C{c}\n" + "".join(f"- [ ] c{c} card {i}\n" for i in range(count)) for c, count in enumerate(columns)) + "%% kanban:settings\n{\"marko-kanban-plugin\":\"board\"}\n%%\n"
def saved(name): key("s", CTRL); time.sleep(.3); return read(name)
def cpu(process): fields = open(f"/proc/{process.pid}/stat").read().rsplit(")", 1)[1].split(); return (int(fields[11]) + int(fields[12])) * 10
def memory(process): return next(int(l.split()[1]) for l in open(f"/proc/{process.pid}/status") if l.startswith("RssAnon")) / 1024

make_notes(); long = board([40, 3, 2, 2, 2, 400]); write("long.md", long)
p = start(folder); click(842, 120); shot("new"); typed("plan"); d.key(ENTER)
expect("a new board is named right away", wait_for(lambda: exists("plan.md")) and not exists("Kanban.md") and "## In Progress" in read("plan.md"), os.listdir(folder)); expect_tabs("in its own tab", "plan.md"); shot("named")
click(262, 160); typed("x"); d.key(ENTER, CTRL); expect("and can be edited", "- [ ] xAdd your first card\n" in saved("plan.md"), read("plan.md"))

click(262, 160); time.sleep(.2); write("plan.md", read("plan.md").replace("xAdd", "Changed")); time.sleep(1); shot("reloaded"); typed("no"); time.sleep(.2); expect("another program's change is shown and the card closed", "- [ ] Changed your" in saved("plan.md"), read("plan.md"))
click(262, 160); typed("mine"); write("plan.md", read("plan.md").replace("Changed", "Theirs")); time.sleep(1); shot("conflict"); expect("a conflict overwrites nothing", "Theirs" in read("plan.md") and "mine" not in read("plan.md"), read("plan.md")); d.key(ENTER); time.sleep(.4); expect("until the user decides", "mineChanged" in read("plan.md"), read("plan.md"))
key("z", CTRL); saved("plan.md")

click(80, row(3)); shot("long"); before = cpu(p)
d.move(340, 400)
for _ in range(12): d.wheel(1)
time.sleep(.3); shot("scrolled"); click(262, 500); typed("Q"); d.key(ENTER, CTRL); text = saved("long.md")
expect("a card in a scrolled column", text.count("Q") == 1 and "Q" in text[text.index("card 20"):text.index("## C1")], text[:900]); key("z", CTRL)
d.move(340, 680)
for _ in range(30): d.wheel(-1)
click(340, 678); typed("last"); shot("last"); d.key(ENTER); expect("adding scrolls to the end", "- [ ] c0 card 39\n- [ ] last\n" in saved("long.md"), read("long.md")[:1200]); key("z", CTRL)
d.move(900, 600)
for _ in range(40): d.wheel(1)
time.sleep(.3); shot("sideways"); key("t", CTRL); shot("dark"); key("t", CTRL); expect("undone", saved("long.md") == long)
key("d", CTRL); time.sleep(.3); click(80, 600); shot("wide")
idle = cpu(p); time.sleep(1.5); idle = cpu(p) - idle
print(f"450 cards: {cpu(p) - before} ms CPU for everything, {idle} ms idle, {memory(p):.1f} MB"); expect("idle", idle <= 10)
expect("clean exit", stop(p))
sys.exit(not all(results))
