"""End-to-end check of pinning in the sidebar, and of pictures in headings. Usage: see window_test.sh."""
from folder_app import *

FILE_PIN, FOLDER_PIN = 202, 190
def pins(): return [os.path.relpath(l.split("\t", 1)[1], folder) for l in session_text().splitlines() if l.startswith("pinned\t")] if os.path.exists(session) else []
def expect_pins(name, *wanted): expect(name, wait_for(lambda: pins() == list(wanted)), f"wanted {wanted}, got {pins()}")

make_notes(); os.makedirs(folder + "/zoo"); write("a very long file name that does not fit.md", "x")
p = start(folder)  # rows: sub, zoo, a very..., alpha, beta, photo
d.move(400, 500); shot("plain"); d.move(80, row(2)); shot("hover"); d.move(FILE_PIN, row(4)); time.sleep(.8); shot("tooltip")
click(FILE_PIN, row(4)); expect_pins("the pin on a row pins it", "beta.md"); expect("without opening it", tabs() == [], tabs()); d.move(400, 500); shot("pinned")
click(80, row(2)); expect_tabs("it is the first file now", "beta.md")
click(FOLDER_PIN, row(1)); expect_pins("folders can be pinned", "beta.md", "zoo")
click(FOLDER_PIN, row(0)); expect_pins("a pinned folder comes first and is unpinned there", "beta.md")
expect("quits", stop(p)); p = start(folder); d.move(400, 500); shot("restored"); expect_pins("pins are remembered", "beta.md")
click(FILE_PIN, row(2)); expect_pins("the same pin unpins")
click(80, row(4)); expect_tabs("and the file goes back to its place", "beta.md")
menu(80, row(3), 1, 0, "menu"); expect_pins("the menu pins too", "alpha.md")
key("w", CTRL); picture = '# <img src="p.svg" width="40"> Title\n'; write("p.svg", '<svg viewBox="0 0 9 9"><rect width="9" height="9" fill="#08f"/></svg>'); write("picture.md", picture); time.sleep(.6)
click(80, row(7)); shot("picture"); click(280, 130); typed("x"); key("s", CTRL); time.sleep(.3); expect("a click behind a picture in a heading", read("picture.md") == picture.replace("> ", ">x "), read("picture.md"))
d.key(BACK); d.key(BACK); key("s", CTRL); time.sleep(.3); expect("deletes the picture as one character", "<img" not in read("picture.md") and "Title" in read("picture.md"), read("picture.md"))
for _ in range(4): key("z", CTRL)
key("s", CTRL); time.sleep(.3); expect("and undo restores it", read("picture.md") == picture, read("picture.md"))
expect("clean exit", stop(p))
sys.exit(not all(results))
