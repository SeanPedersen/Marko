"""End-to-end check of links in documents. Usage: see window_test.sh."""
from folder_app import *

opened = out + "/opened"; os.makedirs(out + "/bin", exist_ok=True)
for tool in ("xdg-open", "dbus-send"):  # nothing may really be opened
    open(f"{out}/bin/{tool}", "w").write(f'#!/bin/sh\necho "{tool} $*" >>"{opened}"\n'); os.chmod(f"{out}/bin/{tool}", 0o755)
os.environ["PATH"] = out + "/bin:" + os.environ["PATH"]
def calls(): return open(opened).read() if os.path.exists(opened) else ""
if os.path.exists(opened): os.remove(opened)

LINES = ["[web page](https://example.com/a?b=c&d)", "[to alpha](alpha.md)", "[[Gamma|to gamma]]", "[without ending](alpha)", "[licence](LICENSE)", "[a picture](photo.xyz)", "[missing one](nope.md)", "[to the end](#the-end)", "**[bold link](beta.md)** and text", "plain www.example.org address", "[locked](locked/a)", f"[overlong]({'n' * 5000})", "[program](tool)"]
text = "\n\n".join(LINES) + "\n" + "\nfiller\n" * 30 + "\n# The end\n"
if os.path.exists(folder + "/locked"): os.chmod(folder + "/locked", 0o755)
make_notes(); write("links.md", text); write("LICENSE", "Free\n"); os.makedirs(folder + "/locked"); os.chmod(folder + "/locked", 0); shutil.copy("/bin/true", folder + "/tool")
def line(i): return 123 + round(45.45 * i)
def back(name): d.key(LEFT, ALT); expect_tabs(name, "links.md")
p = start(folder); click(80, row(5)); expect_tabs("the page is open", "links.md"); shot("page"); X = 270

click(X, line(0)); expect("a click opens a web page", wait_for(lambda: calls() == "xdg-open https://example.com/a?b=c&d\n"), calls())
click(X, line(1)); expect_tabs("a click opens a file", "alpha.md"); back("and back")
click(X, line(2)); expect_tabs("a wiki link", "sub/gamma.md"); back("and back again")
click(X, line(3)); expect_tabs("the ending may be missing", "alpha.md"); back("back from there")
click(X, line(4)); expect_tabs("a text file without ending", "LICENSE"); back("back from the licence")
click(X, line(5)); expect("other files are shown in the file manager", wait_for(lambda: "photo.xyz" in calls()), calls()); expect_tabs("and stay closed", "links.md")
click(X, line(6)); shot("missing"); expect_tabs("a missing file opens nothing", "links.md")
click(X, line(9)); expect("the text beside a link does nothing", calls().count("\n") == 2, calls()); click(X + 60, line(9)); expect("bare addresses are links", wait_for(lambda: "www.example.org" in calls()), calls())
click(X, line(1), MIDDLE_BUTTON); expect_tabs("a middle click opens a tab", "links.md", "alpha.md"); key("w", CTRL); expect_tabs("closed again", "links.md")

for i in (10, 11): click(X, line(i))
expect_tabs("unreadable and overlong targets do no harm", "links.md"); click(X, line(12)); time.sleep(.3); shot("program"); expect("nor does a program", p.poll() is None and "tool" not in calls().split(), calls())
if tabs() != ["links.md"]: d.key(LEFT, ALT); time.sleep(.6)
d.move(X - 15, line(8)); d.button(1); d.move(X + 5, line(8)); time.sleep(.1); d.move(X + 30, line(8)); d.button(0); time.sleep(.3); expect_tabs("selecting inside a link does not open it", "links.md"); shot("selected")
typed("x"); key("s", CTRL); time.sleep(.3); after = read("links.md"); expect("and its text can be edited", after != text and "](beta.md)**" in after and after.replace("x", "").startswith(text.replace("x", "")[:60]), after[:500]); key("z", CTRL); key("s", CTRL); time.sleep(.3); expect("undone", read("links.md") == text)
click(X, line(7)); time.sleep(.5); shot("anchor")
os.chmod(folder + "/locked", 0o755); expect("clean exit", stop(p))
sys.exit(not all(results))
