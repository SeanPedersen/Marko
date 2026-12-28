"""End-to-end check of the formatting row: its buttons switch the style of the current row on and off. Usage: see window_test.sh."""
from folder_app import *

TEXT = "plain row\n\n## heading\n\n- one\n- two\n\n```\nint a;\nint b;\n```\n\nlast\n"
make_notes(); write("text.md", TEXT)
def saved(): key("s", CTRL); time.sleep(.3); return read("text.md")
def button(x): click(x - 16, 90)  # the outline takes some room
BAR = dict(h1=448, h2=485, h3=522, list=571, numbered=607, task=646, quote=698, code=753)
p = start(folder); click(80, row(4)); expect_tabs("the page is open", "text.md"); click(963, 56); time.sleep(.2)

click(300, 159); shot("plain"); button(BAR["h2"]); shot("on"); expect("a heading", saved().startswith("## plain row\n\n## heading"), read("text.md"))
button(BAR["h2"]); expect("and back", saved() == TEXT, read("text.md"))
button(BAR["quote"]); button(BAR["list"]); shot("two"); expect("a list in a quote", saved().startswith("> - plain row\n"), read("text.md"))
button(BAR["quote"]); button(BAR["list"]); expect("both off", saved() == TEXT, read("text.md"))
button(BAR["code"]); shot("code"); expect("a code block", saved().startswith("```\nplain row\n```\n\n"), read("text.md"))
button(BAR["h1"]); expect("which has no headings", saved().startswith("```\nplain row\n"), read("text.md"))
button(BAR["code"]); expect("and text again", saved() == TEXT, read("text.md"))
key("a", CTRL); shot("all"); button(BAR["h1"]); shot("all_headings"); expect("every row", saved() == "# plain row\n\n# heading\n\n# one\n# two\n\n```\nint a;\nint b;\n```\n\n# last\n", read("text.md"))
button(BAR["h1"]); expect("the selection stays, so it can be undone", saved() == "plain row\n\nheading\n\none\n\ntwo\n\n```\nint a;\nint b;\n```\n\nlast\n", read("text.md")); shot("all_plain")
expect("clean exit", stop(p))
sys.exit(not all(results))
