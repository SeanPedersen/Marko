"""End-to-end check of folders, tabs, search and the session. Usage: see window_test.sh."""
from folder_app import *

def cpu(): return sum(map(int, open(f"/proc/{p.pid}/stat").read().rsplit(")", 1)[1].split()[11:13]))
def rss(): return int(next(l for l in open(f"/proc/{p.pid}/status") if l.startswith("VmRSS")).split()[1]) / 1024
make_notes(); p = start(); shot("home")
expect("home page without a session", p.poll() is None)
key("o", CTRL | SHIFT); subprocess.run(["wl-copy", "--", folder + "/"], check=True, timeout=5); time.sleep(.2); key("v", CTRL); shot("picker"); d.key(ENTER); time.sleep(.3)
click(80, row(1)); expect_tabs("a click in the tree opens a file", "alpha.md")
click(80, row(2), MIDDLE_BUTTON); expect_tabs("a middle click opens a tab", "alpha.md", "beta.md")
click(80, row(0)); click(80, row(2)); expect_tabs("a plain click reuses the tab", "alpha.md", "sub/gamma.md")
d.key(LEFT, ALT); expect_tabs("back", "alpha.md", "beta.md"); d.key(RIGHT, ALT); expect_tabs("forward", "alpha.md", "sub/gamma.md"); shot("tabs")
key("w", CTRL); expect_tabs("Ctrl+W closes the tab", "alpha.md")
key("t", CTRL | SHIFT); expect_tabs("Ctrl+Shift+T brings it back", "alpha.md", "sub/gamma.md")
key("f", CTRL | SHIFT); typed("needle"); time.sleep(.4); shot("search"); d.key(ESC)
click(148, 58); typed("fresh"); shot("new_file"); d.key(ENTER); expect("new file gets .md", wait_for(lambda: exists("fresh.md")))
typed("hello"); key("s", CTRL); time.sleep(.2); expect("typing goes to the new file", read("fresh.md").strip() == "hello", read("fresh.md"))
os.rename(folder + "/fresh.md", folder + "/moved.md"); expect_tabs("tabs follow a rename by another program", "alpha.md", "moved.md")
typed("x"); expect("and saving goes to the new name", wait_for(lambda: "x" in read("moved.md")) and not exists("fresh.md"))
os.remove(folder + "/moved.md"); time.sleep(.4); typed("y"); time.sleep(1.8); shot("deleted"); expect("autosave does not bring back a deleted file", not exists("moved.md"))
key("s", CTRL); expect("Ctrl+S does", wait_for(lambda: exists("moved.md")))
def beside_sidebar(name):  # the pixels right of the sidebar and below the title bar
    shot(name); pixels = open(f"{out}/{name}.ppm", "rb").read()[-1280 * 720 * 3:]
    return [pixels[(y * 1280 + 221) * 3:(y + 1) * 1280 * 3] for y in range(40, 720)]
time.sleep(2.6)  # until the notice is gone
for page in ("text", "home"):
    if page == "home": click(54, 20); d.move(700, 600)
    shown = beside_sidebar(page + "_with_sidebar"); key("d", CTRL); hidden = beside_sidebar(page + "_without_sidebar"); key("d", CTRL)
    expect(f"the sidebar moves nothing: {page}", shown == hidden)
d.key(TAB, CTRL)
d.move(WINDOW_X + 219, 400); d.button(1); d.move(WINDOW_X + 260, 400); d.move(WINDOW_X + 300, 400); d.button(0); expect("the sidebar can be resized", wait_for(lambda: "sidebar-width\t300000" in session_text()), session_text())
key(",", CTRL); shot("settings"); d.key(ESC)
time.sleep(2.6); used = cpu(); time.sleep(2); expect("idle uses no CPU", cpu() == used); print(f"folder and two tabs: {rss():.1f} MB")
before = tabs(); expect("quits cleanly", stop(p)); p = start(); shot("restored"); expect("the session is restored", tabs() == before and len(before) == 2, session_text()); expect("quits again", stop(p))
saved = session_text(); p = start(folder + "/beta.md"); expect("a single file opens", p.poll() is None); shot("single_file")
click(80, row(3)); typed("W"); key("s", CTRL); expect("with its folder in the sidebar", wait_for(lambda: "W" in read("alpha.md")), read("alpha.md"))
def ink(name):  # which rows and columns of the document hold text, whatever its colour
    data = open(f"{out}/{name}.ppm", "rb").read()[-1280 * 720 * 3:]; at = lambda x, y: data[(y * 1280 + x) * 3 + 1]
    left, right, top, bottom = 305, 1000, 80, 640; back = at(left, top)
    marks = {(x, y) for y in range(top, bottom) for x in range(left, right) if abs(at(x, y) - back) > 90}
    return {x for x, _ in marks}, {y for _, y in marks}
def theme(): return next(l for l in session_text().splitlines() if l.startswith("theme"))
d.key(27, CTRL)  # zoomed, so that small differences in line height are not rounded away
key("t", CTRL); expect("the theme button goes to dark", wait_for(lambda: theme() == "theme\t3"), session_text()); time.sleep(3); shot("dark"); key("t", CTRL); shot("light"); light, dark = ink("light"), ink("dark"); expect("switching themes moves no text", len(light[1]) > 20 and light == dark, [sorted(a ^ b) for a, b in zip(light, dark)]); expect("and back to light", wait_for(lambda: theme() == "theme\t0"), session_text())
expect("and quits", stop(p))
expect("without replacing the session", [l for l in session_text().splitlines() if l.startswith("tab")] == [l for l in saved.splitlines() if l.startswith("tab")], session_text())
sys.exit(not all(results))
