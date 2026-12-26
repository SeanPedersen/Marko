// Editing tests. "^" marks the caret, "[" "]"-style ranges use « ». Sources are Markdown before and after one operation.
#include "../src/editor.h"
#include "../src/file_store.h"
#include "../src/row_style.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

int failures = 0, checks = 0;
std::string directory;

void check(bool ok, const std::string &what) { checks++; if (!ok) { failures++; printf("FAIL %s\n", what.c_str()); } }

struct Setup { std::string source; size_t caret = std::string::npos, begin = std::string::npos, end = std::string::npos; };

Setup parse_marks(std::string s) {
    Setup out;
    const auto take = [&](const char *mark) { const size_t at = s.find(mark); if (at != s.npos) s.erase(at, std::string_view(mark).size()); return at; };
    out.begin = take("«");
    out.end = take("»");
    out.caret = take("^");
    out.source = s;
    return out;
}

void put(Editor &e, const Setup &s, const char *name) {
    const std::string path = directory + "/" + name;
    size_t hash = 0;
    std::string error;
    write_text_file(path, s.source, {}, hash, error);
    if (!e.begin_editing(path, error)) { check(false, error); return; }
    const auto place = [&](size_t source, bool extend) { e.set_caret(text_from_source(e.doc, source), extend); };
    if (s.begin != std::string::npos) { place(s.begin, false); place(s.end, true); }
    else place(s.caret, false);
}

void expect(const char *before, const std::function<void(Editor &)> &action, const char *after, const char *name = "t.md") {
    Editor e;
    const Setup setup = parse_marks(before);
    put(e, setup, name);
    action(e);
    const std::string got = e.source();
    check(got == after, std::string("\n  before: ") + before + "\n  wanted: " + after + "\n  got:    " + got);
    while (e.undo()) {}
    check(e.source() == setup.source, std::string("undo restores: ") + before + "\n  got: " + e.source());
}

void put_picture() { size_t hash = 0; std::string error; write_text_file(directory + "/p.svg", "<svg width=\"20\" height=\"10\"/>", {}, hash, error); }

auto type(const char *text) { return [text](Editor &e) { for (size_t i = 0; text[i];) { const size_t n = next_cluster(text, i); e.type(std::string_view(text).substr(i, n - i)); i = n; } }; }
auto run(Editor::Operation op) { return [op](Editor &e) { e.edit(op); }; }
const auto enter = [](Editor &e) { e.enter(); };
const auto back = run(erase_backward), del = run(erase_forward);
auto style(Style s) { return run([s](const EditContext &c) { return toggle_style(c, s); }); }
auto block(RowStyle s) { return run([s](const EditContext &c) { return toggle_row_style(c, s); }); }
auto table(TableEdit t) { return run([t](const EditContext &c) { return edit_table(c, t); }); }
template <typename... F> auto seq(F... f) { return [=](Editor &e) { (f(e), ...); }; }

void pictures() {
    put_picture();
    size_t hash = 0;
    std::string error;
    write_text_file(directory + "/pictures.md", "# <img src=\"p.svg\" width=\"9\"> title\n\na ![x](p.svg) b **c ![y](p.svg \"t\")** d\n\n![z](p.svg)\n\n- ![](p.svg) item\n- [![l](p.svg)](http://u)\n\n| ![x](p.svg) | b |\n| --- | --- |\n| c | d ![x](p.svg) |\n\n> ![q](p.svg)![r](p.svg) end\n", {}, hash, error);
    expect("# <img src=\"p.svg\" width=\"9\"> tit^le", type("X"), "# <img src=\"p.svg\" width=\"9\"> titXle");
    expect("# <img src=\"p.svg\">^ title", back, "#  title");
    expect("a ![x](p.svg)^ b", back, "a  b");
    expect("a ^![x](p.svg) b", del, "a  b");
    expect("a ![x](p.svg)^ b", type("c"), "a ![x](p.svg)c b");
    expect("a ^![x](p.svg) b", type("c"), "a c![x](p.svg) b");
    expect("a ![x [y]](<p.svg> \"t)\") b^", type("c"), "a ![x [y]](<p.svg> \"t)\") bc");
    expect("![](none.png) a ![](p.svg)^ b", back, "![](none.png) a  b");
    expect("a [![x](p.svg)](http://u) b^", type("c"), "a [![x](p.svg)](http://u) bc");
    expect("a ![x][r]^ b\n\n[r]: p.svg", back, "a  b\n\n[r]: p.svg");
    expect("| a | b |\n| --- | --- |\n| ![x](p.svg)^ | 2 |\n", back, "| a | b |\n| --- | --- |\n|  | 2 |\n");
    expect("![x](p.svg)\n\nnext^", type("c"), "![x](p.svg)\n\nnextc");
    expect("- ![x](p.svg)\n- b^", type("c"), "- ![x](p.svg)\n- bc");
    expect("a $x$^ b", back, "a  b");
    expect("a ^$x$ b", del, "a  b");
    expect("a $\\frac{a}{b}$^ b", type("c"), "a $\\frac{a}{b}$c b");
    expect("$$\nx\n$$\n\nb^", type("c"), "$$\nx\n$$\n\nbc");
    expect("$5 and $10^", type("0"), "$5 and $100");
    const auto kinds = [](const std::string &source) { std::string out; for (const Block &b : parse_document(directory + "/k.md", source).blocks) out += b.kind == BlockKind::Image ? 'I' : b.kind == BlockKind::Heading ? 'H' : 'P'; return out; };
    check(kinds("![x](p.svg)") == "I" && kinds("<img src=\"p.svg\">\n\n# t") == "IH" && kinds("<p align=\"center\">\n  <img src=\"p.svg\">\n</p>") == "I", "a picture alone is a block");
    check(kinds("# ![x](p.svg) t") == "H" && kinds("a ![x](p.svg)") == "P" && kinds("![x](p.svg) ![x](p.svg)") == "P", "others are in the text");
    const Document heading = parse_document(directory + "/k.md", "# <img src=\"p.svg\"> title");
    check(heading.block_text(heading.blocks[0]) == "title", "outline without the picture");
}

void wiki_links() {
    expect("a [[No^te]] b", type("X"), "a [[NoXte]] b");
    expect("a [[Note|la^bel]] b", type("X"), "a [[Note|laXbel]] b");
    expect("a [[Note|label]] b^", type("X"), "a [[Note|label]] bX");
    expect("a [[Note|label]]^ b", back, "a [[Note|labe]] b");
    expect("[[Note]]", type(""), "[[Note]]");
    size_t hash = 0;
    std::string error;
    write_text_file(directory + "/links.md", "# [[Note]] title\n\na [[Note|label]] b **[[Bold]]** [c](d.md) [[x#y]]\n\n- [[One]]\n- [ ] [[Two|2]] end\n\n| [[A]] | [[Two\\|b]] |\n| --- | --- |\n| c | [[D]] e |\n", {}, hash, error);
}

void links() {
    const auto link = [](const char *address) { return run([address](const EditContext &c) { return set_link(c, address); }); };
    expect("a «b c» d", link("http://u"), "a [b c](http://u) d");
    expect("a wo^rd d", link(" note.md "), "a [word](note.md) d");
    expect("a **b «c» d** e", link("u"), "a **b [c](u) d** e");
    const auto paste = [](const char *pasted) { return run([pasted](const EditContext &c) { const auto linked = paste_link(c, pasted); return linked ? linked : insert_text(c, pasted); }); };
    expect("a «b c» d", paste("https://x.org/a_(b)\n"), "a [b c](https://x.org/a_(b)) d");
    expect("a «b» d", paste("www.x.org"), "a [b](https://www.x.org) d");
    expect("a **«b»** d", paste("mailto:a@x.org"), "a [**b**](mailto:a@x.org) d");
    expect("| a |\n| --- |\n| «b» |", paste("http://u"), "| a |\n| --- |\n| [b](http://u) |");
    expect("a [«b»](http://u) d", paste("http://v"), "a [b](http://v) d");
    expect("a b^ d", paste("http://u"), "a bhttp://u d");
    expect("a «b» d", paste("see http://u"), "a see http://u d");
    expect("a «https://u.org» d", paste("https://v.org"), "a https://v.org d");
    expect("```\na «b» d\n```", paste("http://u"), "```\na http://u d\n```");
    expect("a «b» d", paste("http://u"), "a http://u d", "t.txt");
    expect("a «c» **d** e", seq(link("u"), style(kBold)), "a [**c**](u) **d** e");
    expect("# «T»itle", link("u"), "# [T](u)itle");
    expect("- [ ] «task»", link("u"), "- [ ] [task](u)");
    expect("| a | b |\n| --- | --- |\n| «x» | y |\n", link("p|q"), "| a | b |\n| --- | --- |\n| [x](p%7Cq) | y |\n");
    expect("«a»", link("my file (1.md"), "[a](my%20file%20%281.md)");
    expect("«a»", link("x_(y)"), "[a](x_(y))");
    expect("«a»", link("www.x.org"), "[a](https://www.x.org)");
    expect("a ^ b", link("u.md"), "a [u.md](u.md) b");
    expect("«one\n\ntwo»", link("u"), "one\n\ntwo");
    expect("```\n«code»\n```\n", link("u"), "```\ncode\n```\n");
    expect("«a»", link(""), "a");
    expect("a [b^c](old \"title\") d", link("new"), "a [bc](new \"title\") d");
    expect("a [b^c](<o ld>) d", link("new"), "a [bc](new) d");
    expect("a [**b^c**](old) d", link(""), "a **bc** d");
    expect("a **[b^c](old)** d", link(""), "a **bc** d");
    expect("a [b^c][r] d\n\n[r]: old", link("new"), "a [bc](new) d\n\n[r]: old");
    expect("a [r^r] d\n\n[rr]: old", link(""), "a rr d\n\n[rr]: old");
    expect("a https://x^.org d", link("http://y.org"), "a [https://x.org](http://y.org) d");
    expect("a <https://x^.org> d", link("http://y.org"), "a [https://x.org](http://y.org) d");
    expect("a [[No^te]] d", link("Other"), "a [[Other]] d");
    expect("a [[Note|la^bel]] d", link("Other#x"), "a [[Other#x|label]] d");
    expect("a [[Note|la^bel]] d", link("https://x.org"), "a [label](https://x.org) d");
    expect("a [[Note|la^bel]] d", link(""), "a label d");
    expect("| a | b |\n| --- | --- |\n| [[N\\|x^y]] | y |\n", link("M"), "| a | b |\n| --- | --- |\n| [[M\\|xy]] | y |\n");
    expect("a [[N«ot»e]] b", style(kBold), "a **[[Note]]** b");
    expect("a «x [[Note|label]] y» b", style(kBold), "a **x [[Note|label]] y** b");
    expect("a **[[Note|la^bel]]** b", style(kBold), "a [[Note|label]] b");
    expect("a [[N]]^ b", back, "a  b");
    expect("a [[Note|n]]^ b", back, "a  b");
}

void typing() {
    expect("ab^cd", type("X"), "abXcd");
    expect("one^\n\ntwo", type(" more words"), "one more words\n\ntwo");
    expect("a **bo^ld** c", type("X"), "a **boXld** c");
    expect("**bold^**", type("er"), "**bolder**");
    expect("**bold^** x", type(" y"), "**bold** y x");
    expect("x &amp; y^", type("z"), "x &amp; yz");
    expect("a \\* b^", type("c"), "a \\* bc");
    expect("- it^em **x** [l](http://u)\n- b", type("Q"), "- itQem **x** [l](http://u)\n- b");
    expect("[link^](http://u) z", type("s"), "[links](http://u) z");
    expect("«hello» world", type("X"), "X world");
    expect("a «b **c» d** e", type("X"), "a X **d** e");
    expect("^", type("# Hi"), "# Hi");
    expect("", type("- a"), "- a");
    expect("a^", type(" **b** c"), "a **b** c");
    expect("> quo^te\n> two", type("X"), "> quoXte\n> two");
    expect("| a | b |\n| --- | --- |\n| 1^ | 2 |\n| 3 | 4 |\n", type("|x y"), "| a | b |\n| --- | --- |\n| 1\\|x y | 2 |\n| 3 | 4 |\n");
    expect("```c\nint ^x;\n```\n", type("*"), "```c\nint *x;\n```\n");
    expect("Grüße 你^好", type("们"), "Grüße 你们好");
    expect("---\ntitle: a^\n---\n\ntext", type("b"), "---\ntitle: ab\n---\n\ntext");
    expect("<p align=\"center\">hel^lo</p>\n\nx", type("X"), "<p align=\"center\">helXlo</p>\n\nx");
}

void paragraphs() {
    expect("ab^cd", enter, "ab\n\ncd");
    expect("one^\n\ntwo", seq(enter, type("new")), "one\n\nnew\n\ntwo");
    expect("one ^two", enter, "one \n\ntwo");
    expect("# Ti^tle", enter, "# Ti\n\ntle");
    expect("- a^\n- b", seq(enter, type("x")), "- a\n- x\n- b");
    expect("1. a^\n", seq(enter, type("x")), "1. a\n2. x\n");
    expect("- [x] a^", seq(enter, type("x")), "- [x] a\n- [ ] x");
    expect("- a^", seq(enter, enter, type("p")), "- a\n\np");
    expect("  - a^", seq(enter, type("b")), "  - a\n  - b");
    expect("> q^", seq(enter, type("r")), "> q\n>\n> r");
    expect("**ab^cd**", enter, "**ab**\n\n**cd**");
    expect("**ab^** c", enter, "**ab**\n\nc");
    expect("a **^b**", enter, "a \n\n**b**");
    expect("```\nab^cd\n```", enter, "```\nab\ncd\n```");
    expect("```\n  ab^\n```", seq(enter, type("x")), "```\n  ab\n  x\n```");
    expect("^", seq(type("```py"), enter, type("x=1")), "```py\nx=1\n```");
    expect("a^\n\nb", seq(enter, type("---"), enter, type("c")), "a\n\n---\n\nc\n\nb");
    expect("| a^ | b |\n|---|---|\n| 1 | 2 |", enter, "| a<br> | b |\n|---|---|\n| 1 | 2 |");
    expect("a «b\n\nc» d", enter, "a \n\nd");
    expect("- a^", run(insert_line_break), "- a\\\n  ");
}

void erasing() {
    expect("abc^", back, "ab");
    expect("a^bc", del, "ac");
    expect("one\n\n^two", back, "onetwo");
    expect("one^\n\ntwo", del, "onetwo");
    expect("one^\n\n- two", del, "onetwo");
    expect("# ^head", back, "head");
    expect("- a\n- ^b\n- c", back, "- a\n\nb\n\n- c");
    expect("> ^q", back, "q");
    expect("a **b^** c", back, "a  c");
    expect("**bold x^**", back, "**bold** ");
    expect("[a^](http://u) b", back, " b");
    expect("a «b\n\n# c\n\n- d» e", back, "a  e");
    expect("a **«b** c» d", back, "a  d");
    expect("«# a\n\nb»", back, "");
    expect("x\n\n---\n\n^y", back, "x\n\ny");
    expect("```\n^\n```", back, "");
    expect("x &amp;^ y", back, "x  y");
    expect("e\u0301^", back, "");
    expect("a 👨‍👩‍👧^ b", back, "a  b");
    expect("| «a | b» |\n|---|---|\n| 1 | 2 |\n\nx", back, "|  |  |\n|---|---|\n| 1 | 2 |\n\nx");
    expect("para «one\n\n| a | b» |\n|---|---|\n| 1 | 2 |", back, "para \n\n|  |  |\n|---|---|\n| 1 | 2 |");
}

void styles() {
    expect("a «word» b", style(kBold), "a **word** b");
    expect("a wo^rd b", style(kItalic), "a *word* b");
    expect("a **«word»** b", style(kBold), "a word b");
    expect("a **one «two» three** b", style(kBold), "a **one** two **three** b" + 0);
    expect("«a **b** c»", style(kBold), "**a b c**");
    expect("«a» **b**", style(kBold), "**a** **b**");
    expect("«foo»**bar**", style(kBold), "**foobar**");
    expect("a **«b»** c", style(kItalic), "a ***b*** c");
    expect("see [«the link»](http://u \"T\") x", style(kBold), "see [**the link**](http://u \"T\") x");
    expect("a \\*«b» c", style(kBold), "a \\***b** c");
    expect("| «a» | b |\n|---|---|\n| 1 | 2 |", style(kStrike), "| ~~a~~ | b |\n|---|---|\n| 1 | 2 |");
    expect("a «b\n\nc» d", style(kBold), "a **b**\n\n**c** d");
    expect("a «x» b", style(kCode), "a `x` b");
    expect("tex^t", block(RowStyle::Heading2), "## text");
    expect("## tex^t", block(RowStyle::Heading2), "text");
    expect("## tex^t", block(RowStyle::Heading1), "# text");
    expect("a^", block(RowStyle::Task), "- [ ] a");
    expect("«a\n\nb»", block(RowStyle::Bullet), "- a\n\n- b");
    expect("a^b", block(RowStyle::Quote), "> ab");
    expect("a^b", seq(block(RowStyle::Code), type("X")), "```\naXb\n```");
    expect("- [ ] a^\n- [x] b", run([](const EditContext &c) { return toggle_task(c, 1); }), "- [ ] a\n- [ ] b");
    expect("- a\n- b^", run([](const EditContext &c) { return indent_item(c, false); }), "- a\n  - b");
    expect("- a\n  - b^", run([](const EditContext &c) { return indent_item(c, true); }), "- a\n- b");
    expect("1. a\n2. b^", run([](const EditContext &c) { return indent_item(c, false); }), "1. a\n   2. b");
}

// "on" and "off" are what the buttons show before each click.
auto shows(const char *wanted) { return [wanted](Editor &e) {
    constexpr const char *kNames[] = {"h1", "h2", "h3", "list", "1.", "task", "quote", "code"};
    const RowStyles styles = row_styles(e.context());
    std::string got;
    for (unsigned i = 0; i < 8; i++) if (styles.has((RowStyle)i)) got += (got.empty() ? "" : " ") + std::string(kNames[i]);
    check(got == wanted, std::string("shows '") + wanted + "', got '" + got + "' in " + e.source());
}; }

void rows() {
    expect("a\n\n    x^", type("y"), "a\n\n    xy");
    const auto h1 = block(RowStyle::Heading1), h2 = block(RowStyle::Heading2), list = block(RowStyle::Bullet), numbered = block(RowStyle::Numbered), task = block(RowStyle::Task), quote = block(RowStyle::Quote), code = block(RowStyle::Code);
    expect("a^", seq(shows(""), h1, shows("h1"), h2, shows("h2"), h2, shows("")), "a");
    expect("^", seq(shows(""), h1, shows("h1"), type("x")), "# x");
    expect("a^\n\nb", seq(enter, task, shows("task"), type("x")), "a\n\n- [ ] x\n\nb");
    expect("#### a^", seq(shows(""), h1), "# a");
    expect("- [x] a^", seq(shows("task"), list, shows("list"), numbered, shows("1."), numbered, shows("")), "a");
    expect("> - a^", seq(shows("list quote"), quote, shows("list")), "- a");
    expect("> - a^", list, "> a");
    expect("- # a^", seq(shows("h1 list"), h1, shows("list")), "- a");
    expect("- # a^", seq(list, shows("h1")), "# a");
    // a row may be written on several lines
    expect("a\nb^\nc", h1, "# a b c");
    expect("a\nb^\nc", seq(quote, shows("quote")), "> a\n> b\n> c");
    expect("> a\n> b^", seq(shows("quote"), quote, shows("")), "a\nb");
    expect("> a\nb^", quote, "a\nb");
    expect("- a\n  b^", seq(shows("list"), list), "a\nb");
    expect("Title^\n===\n\nx", seq(shows("h1"), h1), "Title\n\nx");
    expect("Title^\n---\n\nx", seq(shows("h2"), h1), "# Title\n\nx");
    expect("# a^ #\nb", h1, "a\n\nb");
    // rows between forced line breaks
    expect("- [ ] a^", seq(run(insert_line_break), type("b"), h1, shows("h1")), "- [ ] a\n  # b");
    expect("a\\\nb^\\\nc", seq(h1, shows("h1")), "a\n# b\nc");
    expect("a  \nb^  \nc", list, "a\n- b\n\nc");
    expect("a\\\nb^", quote, "a\n> b");
    expect("«a\\\nb»", seq(quote, shows("quote"), quote), "a\\\nb");
    expect("«a\\\nb»", list, "- a\n- b");
    // neighbours stay what they are
    expect("- a\n- b^\n- c", list, "- a\n\nb\n\n- c");
    expect("- a^\n  - b\n  - c\n- d", list, "a\n\n- b\n- c\n- d");
    expect("1. a^\n\n    b\n2. c", numbered, "a\n\n b\n2. c");
    expect("> a\n>\n> b^", quote, "> a\n>\nb");
    // several rows
    expect("«a\n\n# b»", seq(shows(""), h1, shows("h1"), h1, shows("")), "a\n\nb");
    expect("«- a\n- b\n- c»", seq(shows("list"), list, shows(""), list, shows("list")), "- a\n\n- b\n\n- c");
    expect("«- a\n  - b»\n- c", list, "a\n\nb\n\n- c");
    // code
    expect("a^", seq(code, shows("code"), h1, list, shows("code"), code, shows("")), "a");
    expect("a\\\nb^", seq(code, shows("code")), "a\n```\nb\n```");
    expect("^", seq(code, shows("code"), code, shows("")), "");
    expect("a\nb^", seq(code, shows("code")), "```\na\nb\n```");
    expect("x\n```c\nint a;\nint b^;\n\n    c\n```\ny", seq(shows("code"), code, shows("")), "x\n\nint a;  \nint b;\n\nc\n\ny");
    expect("> ```\n> x^\n> ```\n> y", seq(shows("code"), code, shows("quote")), "> x\n>\n> y");
    expect("- ```\n  x^\n  ```\n- y", seq(code, shows("list")), "- x\n\n- y");
    expect("~~~~\n~~~\n^~~~~", seq(shows("code"), code), "~~~");
    expect("a\n\n    x^\n    y", seq(shows("code"), code, shows("")), "a\n\nx  \ny");
    expect("«a\n\n- b»", seq(code, shows("code"), code, shows("")), "a\n\n- b");
    expect("> a^\n> b", seq(code, shows("code"), code, shows("quote")), "> a  \n> b");
    expect("| a^ |\n|---|", seq(shows(""), h1, code), "| a |\n|---|");
}

void tables() {
    const char *base = "x\n\n| a | b |\n|:--|---|\n| 1^ | **2** |\n| 3 | 4 |\n\ny";
    expect(base, seq(table(TableEdit::RowBelow), type("n")), "x\n\n| a | b |\n|:--|---|\n| 1 | **2** |\n| n |  |\n| 3 | 4 |\n\ny");
    expect(base, seq(table(TableEdit::RowAbove), type("n")), "x\n\n| a | b |\n|:--|---|\n| n |  |\n| 1 | **2** |\n| 3 | 4 |\n\ny");
    expect(base, table(TableEdit::DeleteRow), "x\n\n| a | b |\n|:--|---|\n| 3 | 4 |\n\ny");
    expect(base, seq(table(TableEdit::ColumnRight), type("n")), "x\n\n| a |  | b |\n|:--| --- |---|\n| 1 | n | **2** |\n| 3 |  | 4 |\n\ny");
    expect(base, seq(table(TableEdit::ColumnLeft), type("n")), "x\n\n|  | a | b |\n| --- |:--|---|\n| n | 1 | **2** |\n|  | 3 | 4 |\n\ny");
    expect(base, table(TableEdit::DeleteColumn), "x\n\n| b |\n|---|\n| **2** |\n| 4 |\n\ny");
    expect(base, table(TableEdit::AlignCenter), "x\n\n| a | b |\n| :---: |---|\n| 1 | **2** |\n| 3 | 4 |\n\ny");
    expect("a^", seq(run(insert_table), type("H")), "a\n\n| HColumn 1 | Column 2 |\n| --- | --- |\n|  |  |\n|  |  |");
    const auto next_cell = [](Editor &e) { e.set_caret(e.next_stop(e.focus, true), false); };
    expect("| a | b^ |\n|---|---|\n|  |  |\n|  |  |\n", seq(next_cell, type("1"), next_cell, type("2"), next_cell, type("3 4"), next_cell, type("5")), "| a | b |\n|---|---|\n| 1 | 2 |\n| 3 4 | 5 |\n");
}

void formulas() {
    const auto show = [](Editor &e) { e.update_open_formula(); };
    const auto click = [](Editor &e) { for (const Span &s : e.doc.spans) if (s.formula != kNoFormula) return e.enter_formula(s.begin); check(false, "a formula to click"); };
    const auto right = [](Editor &e) { e.set_caret(e.next_stop(e.focus, true), false); e.update_open_formula(); };
    const auto left = [](Editor &e) { e.set_caret(e.next_stop(e.focus, false), false); e.update_open_formula(); };
    expect("a $x$ b^", seq(click, type("y")), "a $yx$ b");
    expect("a $x$ b^", seq(click, right, type("y")), "a $xy$ b");
    expect("a $x$ b^", seq(click, right, back, type("\\pi")), "a $\\pi$ b");
    expect("a $x$^ b", seq(show, back, back, type("z$")), "a $z$ b");
    expect("a ^$x$ b", seq(show, right, right, type("^2")), "a $x^2$ b");
    expect("a $x$ ^b", seq(left, left, type("2")), "a $x2$ b");
    expect("$$\nx\n$$\n\nb^", seq(click, type("y"), right, enter, type("z")), "$$\nyx\nz\n$$\n\nb");
    expect("> $$\n> x\n> $$\n\nb^", seq(click, right, enter, type("z")), "> $$\n> x\n> z\n> $$\n\nb");
    expect("- $$x$$\n\nb^", seq(click, type("y")), "- $$yx$$\n\nb");
    expect("| $x$ | b^ |\n|---|---|\n", seq(click, type("y")), "| $yx$ | b |\n|---|---|\n");
    expect("$$\nx\n$$^\n\nb", back, "\n\nb");
    expect("> a\n>\n> $$\n> x\n> $$^", back, "> a\n>\n> ");
    expect("a $$$$^", type("x"), "a $$$$x");
    expect("$$\\text{a $x$ b}$$\n\nb^", seq(click, type("y")), "$$y\\text{a $x$ b}$$\n\nb");
    expect("$$\\ce{$x$ H2O}$$^\n\nb", back, "\n\nb");
    expect("a\n\n$$\n$$^", type("x"), "a\n\n$$\n$$x");
    expect("a\n\n$$^", enter, "a\n\n$$\n\n$$");
    expect("a\n\n$$^", seq(enter, type("x")), "a\n\n$$\nx\n$$");

    Editor e;
    put(e, parse_marks("a $x$ b $y$ c^"), "t.md");
    const auto state = [&](const char *text, size_t formulas, const char *what) { check(std::string_view(e.doc.text).starts_with(text) && e.doc.formulas.size() == formulas, std::string(what) + ": " + e.doc.text); };
    const std::string set(kImageCharacter);
    state(("a " + set + " b " + set + " c").c_str(), 2, "all are set");
    click(e);
    state(("a $x$ b " + set + " c").c_str(), 1, "a click shows only the clicked one");
    check(e.caret_source() == 3 && e.focus == 3, "the caret is behind the dollar sign");
    check(!e.update_open_formula(), "nothing left to do");
    e.set_caret(0, false);
    check(e.update_open_formula(), "leaving it changes the text");
    state(("a " + set + " b " + set + " c").c_str(), 2, "and sets it again");
    check(!e.dirty(), "looking at a formula is not an edit");
}

void plain_and_files() {
    expect("key: v^\nb: 1\n", seq(enter, type("c: 2")), "key: v\nc: 2\nb: 1\n", "t.yaml");
    expect("a\n^b", back, "ab", "t.txt");
    expect("a\n^", type("# *x*"), "a\n# *x*", "t.txt");
    Editor e;
    put(e, parse_marks("foo a foo **foo**^"), "t.md");
    e.replace_ranges({{0, 3}, {6, 9}, {10, 13}}, "ba|r");
    check(e.source() == "ba|r a ba|r **ba|r**", "replace all: " + e.source());

    const std::string path = directory + "/crlf.md";
    std::string error;
    size_t hash = 0;
    write_text_file(path, "a\n\nb\n", {.bom = true, .crlf = true}, hash, error);
    check(e.begin_editing(path, error), "open crlf");
    e.set_caret(1, false);
    e.type("X");
    check(e.save(false, error) == Editor::SaveResult::Saved && !e.dirty(), "save crlf");
    TextFile file;
    read_text_file(path, file, error);
    check(file.text == "aX\n\nb\n" && file.format.crlf && file.format.bom, "line endings and BOM survive");
    write_text_file(path, "other", {}, hash, error);
    e.type("Y");
    check(e.save(false, error) == Editor::SaveResult::ChangedOnDisk, "detects outside changes");
    write_text_file(path, "ä 😀", {.encoding = TextFormat::Encoding::Utf16Be, .bom = true}, hash, error);
    check(e.begin_editing(path, error) && e.source() == "ä 😀", "utf-16 round trip");
}

// Random operations must keep the map consistent, never lose the caret, and be fully undoable.
void random_edits(const std::string &file, unsigned seed, int steps) {
    TextFile input;
    std::string error;
    if (!read_text_file(file, input, error)) { check(false, error); return; }
    Editor e;
    put(e, {.source = input.text, .caret = 0}, "random.md");
    srand(seed);
    const auto pick = [](int n) { return rand() % n; };
    const char *const inputs[] = {"a", " ", "*", "`", "#", "- ", "|", "\n", "**b**", "ü", "[", "> ", "```", "1. ", "<b>", "&", "\\", "_", "$", "$$", "$x$"};
    for (int i = 0; i < steps; i++) {
        if (pick(3) == 0 && !e.doc.text.empty()) { e.set_caret((uint32_t)pick((int)e.doc.text.size()), false); if (pick(3) == 0) e.set_caret((uint32_t)std::min<size_t>(e.doc.text.size(), e.focus + (size_t)pick(60)), true); }
        switch (pick(13)) {
            case 0: case 1: case 2: case 3: e.type(inputs[pick((int)std::size(inputs))]); break;
            case 4: e.enter(); break;
            case 5: e.edit(erase_backward); break;
            case 6: e.edit(erase_forward); break;
            case 7: { const Style s = (Style)(1 << pick(4)); e.edit([s](const EditContext &c) { return toggle_style(c, s); }); break; }
            case 8: {
                const auto s = (RowStyle)pick(8);
                const RowStyles before = row_styles(e.context());
                const std::string source = e.source();
                const size_t caret = e.caret_source();
                if (!e.edit([s](const EditContext &c) { return toggle_row_style(c, s); })) { check(!before.can_toggle(s), "a button that can be clicked does something, seed " + std::to_string(seed)); break; }
                if (row_styles(e.context()).has(s) == before.has(s) && getenv("STRICT")) check(false, "style " + std::to_string((int)s) + (before.has(s) ? " off" : " on") + ", seed " + std::to_string(seed) + " step " + std::to_string(i) + "\n<<<" + source.substr(caret > 60 ? caret - 60 : 0, 120) + ">>>\n<<<" + e.source().substr(e.caret_source() > 60 ? e.caret_source() - 60 : 0, 130) + ">>>");
                break;
            }
            case 9: { const auto t = (TableEdit)pick(9); e.edit([t](const EditContext &c) { return edit_table(c, t); }); break; }
            case 12: { const char *const addresses[] = {"", "https://x.org", "my file.md", "Note"}; const char *a = addresses[pick(4)]; e.edit([a](const EditContext &c) { return set_link(c, a); }); break; }
            case 10: { const bool o = pick(2); e.edit([o](const EditContext &c) { return indent_item(c, o); }); break; }
            default: if (pick(4) == 0) e.undo(); else e.edit(pick(2) ? insert_table : insert_line_break); break;
        }
        if (pick(4)) { // as the window does, except while selecting
            const size_t caret = e.caret_source();
            const bool changed = e.update_open_formula();
            if (e.caret_source() != caret || (changed && e.update_open_formula())) { check(false, "showing a formula settles and keeps the caret, seed " + std::to_string(seed) + " step " + std::to_string(i)); return; }
        }
        for (const SourceSegment &m : e.doc.map) {
            if (m.source + m.source_length > e.source().size() || m.text + m.length > e.doc.text.size()) { check(false, "map out of range, seed " + std::to_string(seed)); return; }
            const std::string_view text = std::string_view(e.doc.text).substr(m.text, m.length), source = std::string_view(e.source()).substr(m.source, m.source_length);
            std::string shown(text), original(source); // line breaks are shown as spaces
            for (std::string *s : {&shown, &original}) std::ranges::replace(*s, '\n', ' ');
            if (m.verbatim() && shown != original) { check(false, "map mismatch, seed " + std::to_string(seed) + ": '" + std::string(text) + "' vs '" + std::string(source) + "'"); return; }
        }
        for (size_t s = 1; s < e.doc.map.size(); s++) if (e.doc.map[s].source < e.doc.map[s - 1].source) {
            const SourceSegment &a = e.doc.map[s - 1], &b = e.doc.map[s];
            check(false, "map not ascending, seed " + std::to_string(seed) + " step " + std::to_string(i) + ": " + std::to_string(a.source) + "+" + std::to_string(a.source_length) + " then " + std::to_string(b.source) + "\n---\n" + e.source().substr(b.source > 60 ? b.source - 60 : 0, a.source - b.source + 120) + "\n---");
            return;
        }
    }
    while (e.undo()) {}
    check(e.source() == input.text, "undo everything, seed " + std::to_string(seed));
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) { fputs("usage: edit_test SCRATCH_DIR [MARKDOWN_FILE...]\n", stderr); return 2; }
    directory = argv[1];
    constexpr unsigned kSeedsPerRun = 50;
    const char *offset = getenv("FIRST_SEED"); // lets several processes share the work
    const unsigned first_seed = offset ? (unsigned)atoi(offset) : 1;
    typing(); pictures(); wiki_links(); links(); paragraphs(); erasing(); styles(); rows(); tables(); formulas(); plain_and_files();
    for (unsigned seed = first_seed; seed < first_seed + kSeedsPerRun; seed++) for (const char *file : {"/pictures.md", "/links.md"}) random_edits(directory + file, seed, 80);
    for (int i = 2; i < argc; i++) for (unsigned seed = first_seed; seed < first_seed + kSeedsPerRun; seed++) random_edits(argv[i], seed, 80);
    printf("edit: %d of %d passed\n", checks - failures, checks);
    return failures != 0;
}
