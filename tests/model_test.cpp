// Checks the parts of the interface that need no window: paths, tree, search, session, file operations and git.
// Usage: model_test EMPTY_DIRECTORY (with XDG_DATA_HOME inside it)
#include "../src/platform/linux/file_clipboard.h"
#include "../src/change_marks.h"
#include "../src/file_ops.h"
#include "../src/file_tree.h"
#include "../src/folder_search.h"
#include "../src/document.h"
#include "../src/editor.h"
#include "../src/git.h"
#include "../src/images.h"
#include "../src/ligatures.h"
#include "../src/note_suggestions.h"
#include "../src/paths.h"
#include "../src/picker.h"
#include "../src/picture_glyphs.h"
#include "../src/text.h"
#include "../src/platform/process.h"
#include "../src/session.h"
#include "../src/tabs.h"
#include "../src/text_field.h"
#include "../src/platform/linux/xdg.h"
#include "../src/wiki_link.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>


namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string &what) { if (!ok) { failures++; printf("FAIL %s\n", what.c_str()); } }
void put(const std::string &path, const std::string &text) { std::ofstream(path) << text; }
std::string get(const std::string &path) { std::ostringstream out; out << std::ifstream(path).rdbuf(); return out.str(); }

int run(Process &process, const std::string &directory, const std::vector<std::string> &command) {
    if (!process.start(directory, command)) return -1;
    while (!process.finished()) { Waitable output{process.handle()}; wait_until_ready(output); }
    return process.exit_code();
}

std::string names(const FileTree &tree) {
    std::string out;
    for (const TreeRow &row : tree.rows()) out += std::string(row.depth, '>') + std::string(row.name()) + ' ';
    return out;
}

void test_paths() {
    check(file_name("/a/b.md") == "b.md" && parent_path("/a/b.md") == "/a" && parent_path("/a") == "/" && join_path("/", "a") == "/a", "path parts");
    check(file_stem("a.b.md") == "a.b" && file_stem(".rc") == ".rc", "stem");
    check(is_inside("/a/b", "/a") && !is_inside("/ab", "/a") && is_inside("/ab", "/"), "is_inside");
    check(moved_path("/a/b/c", "/a", "/x") == "/x/b/c" && !moved_path("/ab", "/a", "/x"), "moved_path");
    check(shortened_path("/home/me/work/a.md") == "/h/m/work/" && shortened_path("/a.md") == "/", "shortened_path");
    check(percent_decoded(percent_encoded("/ä b%,.md")) == "/ä b%,.md" && percent_decoded("100%") == "100%", "percent encoding");
    check(is_document("A.MD") && !is_document("md") && !is_document("a.png") && is_document("a.JSON") && !is_document("json"), "is_document");
    check(is_markdown("a.mkd") && !is_markdown("a.txt") && is_note("a.yml") && !is_note("a.json"), "kinds of documents");
    check(!parse_document("/a.mkd", "# b").plain && parse_document("/a.json", "{}").plain, "only Markdown is formatted");
}

void test_tree(const std::string &root) {
    fs::create_directories(root + "/sub/deep");
    put(root + "/b.md", "Needle needle"); put(root + "/A.md", "x"); put(root + "/.hidden.md", "needle"); put(root + "/sub/needle.txt", "x"); put(root + "/z.png", "needle");
    FileTree tree;
    tree.open(root, {}, {}, false);
    check(names(tree) == "sub A.md b.md z.png ", "tree order: " + names(tree));
    tree.toggle(root + "/sub");
    check(names(tree) == "sub >deep >needle.txt A.md b.md z.png ", "open folder: " + names(tree));
    check(tree.visible_directories().size() == 2, "visible directories");
    tree.toggle_pin(root + "/b.md");
    check(names(tree).contains("b.md A.md"), "pinned first");
    fs::last_write_time(root + "/A.md", fs::file_time_type::clock::now() + std::chrono::hours(1));
    tree.toggle_pin(root + "/b.md"); tree.toggle_sort();
    check(names(tree).contains("A.md b.md") || names(tree).contains("A.md z.png"), "newest first: " + names(tree));
    fs::rename(root + "/sub", root + "/moved"); tree.moved(root + "/sub", root + "/moved"); tree.refresh();
    check(names(tree).starts_with("moved >deep"), "open folder stays open after a rename: " + names(tree));

    for (const char *skipped : {"/.hidden", "/moved/node_modules/package", "/dist", "/build", "/moved/target", "/venv/lib"}) { fs::create_directories(root + skipped); put(root + skipped + "/needle.md", "needle"); }
    FolderSearch search;
    search.start(root, "NEEDLE");
    while (search.running()) search.step(5);
    check(search.by_name().size() == 1 && search.by_name()[0].path == root + "/moved/needle.txt", "search by name");
    check(search.by_content().size() == 1 && search.by_content()[0].hits == 2, "search by content");
}

void test_files(const std::string &root) {
    std::string error;
    put(root + "/keep.md", "keep");
    check(!create_file(root + "/keep.md", error) && get(root + "/keep.md") == "keep", "creating never empties an existing file");
    check(create_file(root + "/new.md", error) && !rename_file(root + "/new.md", root + "/keep.md", error) && get(root + "/keep.md") == "keep", "renaming never overwrites");
    check(rename_file(root + "/new.md", root + "/renamed.md", error) && fs::exists(root + "/renamed.md"), "rename");
    check(free_name(root, "keep", ".md") == "keep 2.md", "free name");
    fs::create_directories(root + "/into");
    Process process;
    check(run(process, "/", transfer_command(plan_paste({root + "/keep.md"}, root, false))) == 0 && get(root + "/keep copy.md") == "keep", "copy gets a free name");
    check(run(process, "/", transfer_command(plan_paste({root + "/keep.md"}, root + "/into", true))) == 0 && get(root + "/into/keep.md") == "keep" && !fs::exists(root + "/keep.md"), "move");
    check(plan_paste({root + "/into"}, root + "/into", false).empty() && plan_paste({root + "/gone"}, root, false).empty(), "impossible pastes are skipped");
    check(trash_file(root + "/keep copy.md", error) && !fs::exists(root + "/keep copy.md"), "trash: " + error);
    const std::string trash = xdg_directory("XDG_DATA_HOME", "") + "/Trash";
    check(get(trash + "/files/keep copy.md") == "keep" && get(trash + "/info/keep copy.md.trashinfo").contains("keep%20copy.md\nDeletionDate=20"), "trash can be restored");
}

void test_session(const std::string &root) {
    Session s;
    s.settings.zoom = 1.21f; s.settings.typeface = Typeface::Mono; s.settings.sidebar_open = false; s.folder = "/ä b"; s.active_tab = 1;
    s.tabs = {{"/a\tb.md", 7, 12.5f}, {"/c.md", 0, 0}}; s.recent_files = {"/x", "/y"}; s.pinned = {"/p"};
    check(format_session(parse_session(format_session(s))) == format_session(s), "session round trip");
    check(parse_session(format_session(s)).tabs[0].path == "/a\tb.md", "tab in a file name");
    check(parse_session("zoom\t999999999\ntypeface\t77\nnonsense\ntab\tx").settings.zoom == kMaxZoom, "damaged session");
    s.window = {.width = 900, .height = 650, .maximized = true};
    check(parse_session(format_session(s)).window == s.window, "window size round trip");
    check(parse_session("window-width\t-5\nwindow-height\tx").window == WindowSize{.width = kMinLogicalWidth}, "damaged window size");
    SessionStore first, second;
    first.load(root + "/state/session"); second.load(root + "/state/session");
    first.change([](Session &x) { touch_recent(x.recent_files, "/one", 9); }); second.change([](Session &x) { touch_recent(x.recent_files, "/two", 9); });
    first.flush(); second.flush();
    check(parse_session(get(root + "/state/session")).recent_files == std::vector<std::string>{"/two", "/one"}, "two windows keep each other's changes");
}

void test_git(const std::string &root) {
    Process process;
    fs::create_directories(root + "/notes/in");
    const std::string note = root + "/notes/in/ä note.md", other = root + "/notes/other.md";
    check(run(process, root, {"sh", "-c", "git init -q . && git config user.name t && git config user.email t@example.invalid && git config commit.gpgsign false"}) == 0, "git init: " + process.output());
    put(note, "1\n"); put(other, "1\n");
    const auto status = [&] { check(run(process, root + "/notes", git_status_command()) == 0, "git status"); return parse_git_status(process.output()); };
    check(find_git_directory(root + "/notes/in") == root + "/.git" && find_git_directory("/").empty(), "the repository above");
    check(status()[note] == GitState::Untracked && status()[root + "/notes/in"] == GitState::Untracked, "untracked, also on its folder");
    check(run(process, root, git_commit_command(note, "It's \"one\" $file")) == 0, "commit: " + process.output());
    check(!status().contains(note) && status()[other] == GitState::Untracked, "only the chosen file is committed");
    check(!status().empty() && parse_git_folders(process.output(), root + "/notes") == std::vector<std::string>{root + "/notes/in"}, "folders with committed files");
    check(run(process, root, {"sh", "-c", "git worktree add -q tree && git update-ref refs/remotes/origin/x HEAD"}) == 0, "worktree: " + process.output());
    const auto state = git_state_directories(find_git_directory(root + "/tree/notes"));
    check(state == std::vector<std::string>{root + "/.git/worktrees/tree", root + "/.git/worktrees/tree/logs", root + "/.git/refs/remotes/origin"}, "where a worktree keeps its state");
    check(run(process, root, {"sh", "-c", "git worktree remove tree && git update-ref -d refs/remotes/origin/x"}) == 0, "worktree removed: " + process.output());
    put(note, "2\n");
    check(run(process, root + "/notes/in", git_committed_command("ä note.md")) == 0 && process.output() == "1\n", "the committed text: " + process.output());
    check(run(process, root + "/notes", git_committed_command("other.md")) != 0, "a file that was never committed");
    check(status()[note] == GitState::Modified, "modified");
    check(run(process, root, git_revert_command(note)) == 0 && get(note) == "1\n" && !status().contains(note), "revert");
    check(run(process, root, git_push_command()) != 0 && git_push_error(process.output()).starts_with("fatal: "), "push without a remote: " + process.output());
    check(run(process, root, {"sh", "-c", "git init -q --bare remote.git && git remote add origin ./remote.git && git push -qu origin HEAD"}) == 0, "remote: " + process.output());
    put(note, "3\n");
    check(run(process, root, git_commit_command(note, "three")) == 0 && run(process, root + "/notes", git_push_command()) == 0, "push: " + process.output());
    check(run(process, root, {"sh", "-c", "test \"$(git rev-parse HEAD)\" = \"$(git -C remote.git rev-parse HEAD)\""}) == 0, "the remote has the commit");
    check(run(process, root, {"sh", "-c", "git commit -q --amend -m other"}) == 0 && run(process, root, git_push_command()) != 0 && git_push_error(process.output()).starts_with("[rejected]"), "rejected push: " + process.output());
}

std::string described(std::string_view before, std::string_view after) {
    std::string out;
    for (const LineChange &c : changed_lines(Lines(before), Lines(after))) out += std::to_string(c.before.begin) + "-" + std::to_string(c.before.end) + ">" + std::to_string(c.after.begin) + "-" + std::to_string(c.after.end) + " ";
    return out;
}

void test_line_diff() {
    check(described("a\nb", "a\nb").empty() && described("", "").empty(), "no changes");
    check(described("a\nb\nc", "a\nx\nc") == "1-2>1-2 ", "a changed line");
    check(described("a\nc", "a\nb\nc") == "1-1>1-2 " && described("a\nb\nc", "a\nc") == "1-2>1-1 ", "added and deleted lines");
    check(described("a\nb\nc\nd\ne", "x\nb\nc\ne") == "0-1>0-1 3-4>3-3 ", "separate changes: " + described("a\nb\nc\nd\ne", "x\nb\nc\ne"));
    const ChangedPart part = changed_part("für ä!", "für ö!");
    check(part.before.begin == 5 && part.before.end == 7 && part.after.begin == 5 && part.after.end == 7, "whole characters differ");

    std::mt19937 random(1);
    const auto text = [&](size_t most, unsigned kinds) { std::string out; for (size_t n = random() % most; n > 0; n--) { out += (char)('a' + random() % kinds); if (random() % 8) out += '\n'; } return out; };
    for (int round = 0; round < 3000; round++) {
        const bool large = round % 500 == 0; // too different to compare
        const std::string before = text(large ? 3000 : 14, large ? 26 : 3), after = text(large ? 3000 : 14, large ? 26 : 3);
        const Lines old_lines(before), new_lines(after);
        const auto changes = changed_lines(old_lines, new_lines);
        for (const LineChange &c : changes) { // taking one back leaves only the others
            const std::string restored = apply(after, {restoring_patch(old_lines, new_lines, c)});
            if (changes.size() == 1) check(restored == before, "one change taken back");
        }
        std::string all = after;
        for (auto c = changes.rbegin(); c != changes.rend(); ++c) all = apply(all, {restoring_patch(old_lines, Lines(all), *c)});
        check(all == before, "all changes taken back: " + before + "|" + after + "|" + all);
    }
}

// Rows of a height of 10, one for each block, with a gap of 10 between them.
std::string marks(const std::string &before, const std::string &after) {
    const Document doc = parse_document("/a.md", after, {.editable = true});
    Layout layout;
    for (const Block &b : doc.blocks) {
        const float y = 20 * (float)layout.blocks.size();
        const auto run = (uint32_t)layout.runs.size();
        const bool has_text = b.kind != BlockKind::Rule && b.kind != BlockKind::Image;
        if (has_text) layout.runs.push_back({.begin = b.text_begin, .end = b.text_end, .top = y, .height = 10});
        layout.blocks.push_back({.y = y, .height = 10, .first_run = run, .last_run = (uint32_t)layout.runs.size()});
    }
    const Lines old_lines(before), new_lines(after);
    std::string out;
    for (const ChangeMark &m : place_changes(doc, layout, old_lines, new_lines, changed_lines(old_lines, new_lines))) out += "AMD"[(size_t)m.kind] + std::to_string((int)m.top) + "-" + std::to_string((int)m.bottom) + " ";
    return out;
}

void test_change_marks() {
    const auto expect = [](const std::string &before, const std::string &after, const std::string &wanted) { const std::string got = marks(before, after); check(got == wanted, "marks of " + after + ": " + got + "instead of " + wanted); };
    expect("a\n\nb\n\nc\n", "a\n\nx\n\nc\n", "M20-30 ");
    expect("a\n\nc\n", "a\n\nb\n\nc\n", "A20-30 ");
    expect("a\n\nb\n\nc\n", "a\n\nc\n", "D15-15 ");
    expect("a\n\nb\n", "b\n", "D0-0 ");
    expect("a\n\nb\n", "a\n", "D10-10 ");
    expect("- a\n- b\n- c\n", "- a\n- **b**\n- c\n", "M20-30 ");
    expect("a\n\nb\n", "a\n\n---\n\nb\n", "A20-30 ");
    expect("a\n\n---\n\nb\n", "x\n\n---\n\nb\n", "M0-10 ");
    expect("T\n---\n\n---\n\nb\n", "T\n---\n\n***\n\nb\n", "M20-30 ");
    expect("---\na: 1\n---\n\n---\n", "---\na: 1\n---\n\n***\n", "M20-30 ");
    expect("a\n\nb\n", "a\n\n\n\nb\n", "A15-15 "); // blank lines are not shown
    expect("a\n", "a\nb", "A0-10 "); // the same paragraph
}

void test_pull(const std::string &root) {
    fs::create_directories(root);
    Process process;
    const std::string here = root + "/here", there = root + "/there", config = "git config user.name t && git config user.email t@example.invalid && git config commit.gpgsign false";
    const auto shell = [&](const std::string &script) { check(run(process, root, {"sh", "-c", script}) == 0, script + ": " + process.output()); };
    const auto branch = [&] { run(process, here, git_status_command()); return parse_git_branch(process.output()); };
    const auto pull = [&] { return run(process, here, git_fetch_command()) == 0 && run(process, here, git_merge_command()) == 0; };
    shell("git init -q -b main here && cd here && " + config + " && echo 1 >a.md && git add . && git commit -qm 1");
    check(branch().name == "main" && !branch().tracked, "a branch without a remote");
    shell("git init -q --bare -b main remote.git && cd here && git remote add origin ../remote.git && git push -qu origin main && cd .. && git clone -q remote.git there && cd there && " + config);
    check(branch().tracked && branch().ahead == 0 && branch().behind == 0, "a tracked branch");
    check(pull() && process.output() == "0\n", "nothing to pull: " + process.output());
    shell("cd there && echo 2 >a.md && git commit -qam 2 && echo 3 >b.md && git add . && git commit -qm 3 && git push -q");
    check(run(process, here, git_fetch_command()) == 0 && branch().behind == 2 && branch().ahead == 0 && get(here + "/a.md") == "1\n", "fetching changes no files");
    put(here + "/a.md", "mine\n");
    check(!pull() && get(here + "/a.md") == "mine\n", "changes that are not committed are kept: " + process.output());
    put(here + "/a.md", "1\n");
    check(pull() && process.output() == "2\n" && get(here + "/a.md") == "2\n" && get(here + "/b.md") == "3\n" && branch().behind == 0, "pull: " + process.output());
    shell("cd here && echo 4 >c.md && git add . && git commit -qm 4");
    check(branch().ahead == 1 && pull() && process.output() == "0\n", "commits of our own do not matter: " + process.output());
    shell("cd there && echo 5 >d.md && git add . && git commit -qm 5 && git push -q");
    check(!pull() && process.output().contains("both sides") && branch().ahead == 1 && branch().behind == 1 && !fs::exists(here + "/d.md"), "both sides changed: " + process.output());
    shell("rm -rf remote.git");
    check(run(process, here, git_fetch_command()) != 0, "the remote is gone");
    (void)there;
}

void test_paths_from_above(const std::string &root) {
    fs::create_directories(root + "/a/b"); fs::create_directories(root + "/img/x.png"); fs::create_directories(root + "/a/img");
    put(root + "/img/one.svg", "<svg width=\"7\" height=\"5\"/>"); put(root + "/a/img/two.svg", ""); put(root + "/img/two.svg", ""); put(root + "/Note.md", "");
    check(find_from_above(root + "/a/b", "/img/one.svg", {""}) == root + "/img/one.svg" && find_from_above(root + "/a/b", "/img/two.svg", {""}) == root + "/a/img/two.svg", "nearest folder first");
    check(find_from_above(root + "/a", "/Note", {"", ".md"}) == root + "/Note.md" && find_from_above(root + "/a", root + "/Note.md", {""}) == root + "/Note.md", "ending added, and real absolute paths");
    check(!find_from_above(root + "/a", "/img/x.png", {""}) && !find_from_above(root + "/a", "/", {""}) && !find_from_above("", "/no such file", {""}), "folders are not files");
    check(parse_document(root + "/a/b/n.md", "![p](/img/one.svg)\n").images.size() == 1 && parse_document(root + "/a/b/n.md", "![p](/img/none.svg)\n").images.empty(), "pictures from above");
}

void test_line_at() {
    const auto line = [](const std::string &markdown, const std::string &at) {
        const Document doc = parse_document("/x.md", markdown, {.editable = true});
        const TextRange range = line_at(doc, (uint32_t)doc.text.find(at) + 1);
        return std::string(doc.slice(range.begin, range.end));
    };
    check(line("# Head **bold** end\n\nnext\n", "bold") == "Head bold end" && line("one\n\ntwo words\n\nthree\n", "words") == "two words", "line of a heading and paragraph");
    check(line("- first item\n- second item\n", "second") == "second item" && line("1. [ ] a task\n", "task") == "a task", "line of a list item, without its marker");
    check(line("| aa bb | cc |\n| --- | --- |\n| dd ee | ff |\n", "ee") == "dd ee", "a table cell");
    check(line("```\nint a;\nint b;\nint c;\n```\n", "b;") == "int b;" && line("one  \ntwo\n", "two") == "two", "between line breaks");
    check(line_at(Document{}, 0).empty(), "line of an empty document");
}

void test_note_suggestions(const std::string &root) {
    const auto at = [](const std::string &marked) { // '^' is the caret, in the source
        Editor editor;
        const size_t caret = marked.find('^');
        editor.begin_text("/n.md", marked.substr(0, caret) + marked.substr(caret + 1));
        editor.set_caret(text_from_source(editor.doc, caret), false);
        return editor;
    };
    const auto query = [&](const std::string &marked) { const Editor e = at(marked); const auto q = note_query(e.context()); return q ? std::string(q->text) : "none"; };
    check(query("a [[^") == "" && query("a [[No te^") == "No te" && query("a [[No^te]] b") == "No", "what is typed in a link");
    check(query("a [^") == "none" && query("[[a]] b^") == "none" && query("[[a|b^]]") == "none" && query("[[ a^") == "none" && query("[[a\n\nb^") == "none", "not in a link");
    check(query("`[[a^`") == "none" && query("```\nif [[a^\n```") == "none", "not in code");
    const auto complete = [&](const std::string &marked) { Editor e = at(marked); const bool done = e.edit([](const EditContext &c) { return complete_note(c, "New"); }); return done ? std::string(e.source()).insert(e.caret_source(), "^") : "none"; };
    check(complete("a [[N^") == "a [[New]]^" && complete("a [[N^ and [[b]]") == "a [[New]]^ and [[b]]", "closes the link: " + complete("a [[N^"));
    check(complete("a [[N^ote]] b") == "a [[New]]^ b", "replaces a finished target: " + complete("a [[N^ote]] b"));

    for (const char *part : {"/a", "/b/deep", "/node_modules", "/.hidden"}) fs::create_directories(root + part);
    for (const char *file : {"/Plan.md", "/a/Same.md", "/b/same.md", "/b/deep/Meal plan.md", "/b/x.txt", "/b/C#.md", "/node_modules/plan.md", "/.hidden/plan.md"}) put(root + file, "");
    NoteList list;
    list.start(root);
    while (list.running()) list.step(1);
    using Notes = std::vector<std::string>;
    check(list.notes().size() == 4 && best_notes(list.notes(), "plan", 9) == Notes{"Plan.md", "b/deep/Meal plan.md"} && best_notes(list.notes(), "", 2) == Notes{"Plan.md", "a/Same.md"}, "matching notes");
    check(best_notes(list.notes(), "mpl", 9) == Notes{"b/deep/Meal plan.md"} && best_notes(list.notes(), "deep/", 9).size() == 1 && best_notes(list.notes(), "zz", 9).empty(), "letters and folders");
    check(note_target(list.notes(), "b/deep/Meal plan.md") == "Meal plan" && note_target(list.notes(), "a/Same.md") == "a/Same", "folders only where they are needed");
    for (const std::string &note : list.notes()) check(find_linked_note(root, note_target(list.notes(), note), root + "/x.md") == root + "/" + note, "the suggestion leads back to " + note);

    check(new_note_path(root, "New", root + "/a/x.md") == root + "/a/New.md" && new_note_path(root, "b/New", root + "/a/x.md") == root + "/b/New.md" && new_note_path(root, "v1.2", root + "/x.md") == root + "/v1.2.md", "place for a new note");
    check(!new_note_path(root, "../x", root + "/a/x.md") && !new_note_path(root, "/x", root + "/a/x.md") && !new_note_path(root, "b//x", root + "/x.md") && !new_note_path(root, ".x", root + "/x.md") && !new_note_path(root, "", root + "/x.md") && !new_note_path(root, "x.json", root + "/x.md"), "no place for a note");
}

std::string order(const TabList &list) {
    std::string out;
    for (size_t i = 0; i < list.tabs.size(); i++) out += (i == list.active ? "*" : "") + list.tabs[i].path;
    return out;
}

void test_tabs() {
    TabList list;
    list.open("/a", false); list.open("/b", true); list.open("/c", true); list.open("/a", true);
    check(order(list) == "*/a/b/c", "open files are not opened twice: " + order(list));
    list.move(0, 2); check(order(list) == "/b/c*/a", "move right: " + order(list));
    list.move(0, 2); check(order(list) == "/c*/a/b", "move across the active tab: " + order(list));
    list.open("/d", false); check(order(list) == "/c*/d/b" && list.step_history(false) && order(list) == "/c*/a/b" && list.step_history(true) && order(list) == "/c*/d/b" && !list.step_history(true), "back and forward");
    list.moved("/d", "/e"); check(order(list) == "/c*/e/b", "rename");
    list.close(0); check(order(list) == "*/e/b", "close before the active tab"); list.cycle(false); check(order(list) == "/e*/b", "cycle");
    list.close(1); list.close(0); check(list.active == TabList::kHome && list.take_closed() == "/e" && list.take_closed() == "/b", "home after the last tab");
}

void test_field() {
    TextField field;
    for (const char32_t c : U"notes äb") if (c) field.key(c, {});
    field.key(kKeyLeft, {}); field.key(kKeyBackspace, {});
    check(field.text == "notes b", "typing in a field: " + field.text);
    field.key(kKeyEnd, {}); field.key(kKeyBackspace, {.ctrl = true}); check(field.text == "notes ", "erase a word: " + field.text);
    field.set("ab, c-d äö"); field.key(kKeyHome, {});
    std::string stops; for (int i = 0; i < 5; i++) { field.key(kKeyRight, {.ctrl = true}); stops += std::to_string(field.caret) + " "; }
    for (int i = 0; i < 5; i++) { field.key(kKeyLeft, {.ctrl = true}); stops += std::to_string(field.caret) + " "; }
    check(stops == "2 5 7 12 12 8 6 4 0 0 ", "by words in a field: " + stops);
    field.key(kKeyRight, {.shift = true, .ctrl = true}); check(field.selected() == "ab", "select a word"); field.key(kKeyRight, {}); check(field.caret == 2 && field.selected().empty(), "an arrow key leaves the selection at its end");
    field.key(kKeyDelete, {.ctrl = true}); check(field.text == "ab-d äö", "delete a word forward: " + field.text); field.key(kKeyDown, {.shift = true}); check(field.selected() == "-d äö", "down goes to the end"); field.key(kKeyUp, {}); check(field.caret == 0, "up to the start");
    const auto undo = [&] { field.key('z', {.ctrl = true}); return field.text; }; const auto redo = [&] { field.key('Z', {.shift = true, .ctrl = true}); return field.text; };
    field.set("one"); for (const char32_t c : U" two") if (c) field.key(c, {}); field.key(kKeyBackspace, {.ctrl = true}); field.insert("pasted");
    check(undo() == "one " && undo() == "one two" && undo() == "one" && undo() == "one", "undo in a field: " + field.text); check(redo() == "one two" && redo() == "one " && redo() == "one pasted" && redo() == "one pasted", "redo in a field: " + field.text);
    undo(); field.key('x', {}); check(redo() == "one x" && undo() == "one ", "typing ends redoing"); field.set("new"); check(undo() == "new", "another text cannot be undone to the last");
    check(usual_clipboard_key({kKeyInsert, {.shift = true}}).key == 'v' && usual_clipboard_key({kKeyInsert, {.ctrl = true}}).key == 'c' && usual_clipboard_key({kKeyDelete, {.shift = true}}).key == 'x' && usual_clipboard_key({kKeyDelete, {}}).key == kKeyDelete, "older clipboard keys");
    field.key('a', {.ctrl = true}); field.insert("x\ny"); check(field.text == "x" && field.caret == 1, "paste over a selection");
}

void test_clipboard() {
    const CopiedFiles files{{"/ä b.md", "/c"}, true};
    const auto items = format_copied_files(files);
    const CopiedFiles gnome = parse_gnome_files(items[0].data), kde = parse_uri_list(items[1].data, items[2].data);
    check(gnome.paths == files.paths && gnome.cut && kde.paths == files.paths && kde.cut, "copied files round trip");
    check(parse_uri_list("# x\r\nhttps://a.b\r\nfile://host/c\r\n", "").paths == std::vector<std::string>{"/c"}, "uri list");
}

void test_wiki_links(const std::string &root) {
    fs::create_directories(root + "/a/b"); fs::create_directories(root + "/c"); for (const char *file : {"/a/Note.md", "/a/b/Note.md", "/c/other.md", "/c/v1.2.md"}) put(root + file, "");
    check(find_linked_note(root, "note", root + "/a/b/x.md") == root + "/a/b/Note.md" && find_linked_note(root, "Note", root + "/c/x.md") == root + "/a/Note.md", "nearest note first");
    check(find_linked_note(root, "b/note.md", root + "/x.md") == root + "/a/b/Note.md" && find_linked_note(root, "v1.2", root + "/x.md") == root + "/c/v1.2.md", "wiki link with folder or extension");
    check(!find_linked_note(root, "ther", root + "/x.md") && !find_linked_note(root, "", root + "/x.md") && !find_linked_note("", "other", root + "/x.md"), "no such note");
    put(root + "/a/b/other.json", "");
    check(find_linked_note(root, "other", root + "/a/b/x.md") == root + "/c/other.md" && find_linked_note(root, "other.json", root + "/x.md") == root + "/a/b/other.json", "source code is only linked by its full name");
}

void test_images(const std::string &root) {
    fs::create_directories(root);
    const auto size = [&](const std::string &attributes) { put(root + "/s.svg", "<?xml version=\"1.0\"?>\n<svg\n" + attributes + "><path d=\"M0 0H9\"/></svg>"); int w = 0, h = 0; return image_size(root + "/s.svg", w, h) ? std::to_string(w) + "x" + std::to_string(h) : "none"; };
    check(size("viewBox=\"0 0 128 64\"") == "128x64" && size("width='30' height='20px' viewBox='0,0,1,1'") == "30x20" && size("width=\"100%\" height=\"100%\" viewBox=\"0 0 8 4\"") == "8x4", "svg size");
    check(size("stroke-width=\"3\" width=\"1in\" viewBox=\"0 0 2 1\"") == "96x48" && size("") == "none" && size("viewBox=\"0 0 0 0\"") == "none" && size("width=\"1e9\" height=\"5\"") == "none", "unusual svg size");
    put(root + "/half.svg", "<svg viewBox=\"0 0 10 10\"><rect width=\"5\" height=\"10\" fill=\"#f00\"/></svg>"); put(root + "/broken.svg", "<svg width=\"5\" height=\"5\"><path d=\"M");
    ImageCache cache;
    const Bitmap half = cache.get(root + "/half.svg", 40, 40);
    check(half.argb.size() == 1600 && half.argb[20 * 40 + 5] == 0xFFFF0000 && half.argb[20 * 40 + 35] == 0, "svg pixels");
    put(root + "/gradient.svg", "<svg viewBox=\"0 0 10 10\"><linearGradient id=\"g\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\"><stop offset=\"0\" stop-color=\"#000\"/><stop offset=\"1\" stop-color=\"#fff\"/></linearGradient><rect width=\"10\" height=\"10\" fill=\"url(#g)\"/></svg>");
    const Bitmap gradient = cache.get(root + "/gradient.svg", 40, 40);
    const auto blue = [&](int row) { return (int)(gradient.argb[(size_t)row * 40 + 20] & 0xFF); };
    check(blue(2) < 40 && blue(20) > 100 && blue(20) < 156 && blue(37) > 215, "svg gradient");
    cache.get(root + "/broken.svg", 5, 5); check(cache.get(root + "/missing.svg", 5, 5).argb.empty(), "missing picture");
    const auto shown = [&](const std::string &markdown) { const Document doc = parse_document(root + "/x.md", markdown); return doc.images.empty() ? "none" : std::to_string(doc.images[0].width) + "x" + std::to_string(doc.images[0].height); };
    check(shown("<img src=\"half.svg\" width=\"96\">\n") == "96x96" && shown("<img height=\"20px\" src=\"half.svg\">\n") == "20x20" && shown("<img src=\"half.svg\" width=\"30\" height=\"7\">\n") == "30x7", "size given in html");
    check(shown("<img src=\"half.svg\" width=\"50%\">\n") == "10x10" && shown("![a](half.svg)\n") == "10x10", "natural size");
}

void test_picker(const std::string &root) {
    fs::create_directories(root + "/Alpha/inner"); put(root + "/beta.md", ""); put(root + "/c.png", "");
    Picker picker;
    picker.open(false, root); check(picker.entries().size() == 2 && picker.path_of(0) == root + "/Alpha", "picker lists folders and documents");
    picker.filter("BET"); check(picker.entries().size() == 1 && picker.path_of(0) == root + "/beta.md", "picker filter");
    picker.filter(root + "/Alpha/i"); check(picker.path_of(0) == root + "/Alpha/inner", "typed path"); picker.filter(""); check(picker.directory() == root, "back to where it started");
    picker.open(true, root); check(picker.entries().size() == 1, "folder picker hides files");
}

std::vector<uint8_t> big_endian(std::initializer_list<uint32_t> words) { // each one 16 bits
    std::vector<uint8_t> out;
    for (const uint32_t w : words) { out.push_back((uint8_t)(w >> 8)); out.push_back((uint8_t)w); }
    return out;
}

void test_emoji() {
    // One lookup, in which 5 6 becomes 50 and 5 6 7 becomes 51.
    const std::vector<uint8_t> file = big_endian({0xFFFF, /* table, at 2 */ 1, 0, 0, 0, 10, /* lookups */ 1, 4, /* lookup */ 4, 0, 1, 8, /* subtable */ 1, 8, 1, 14, /* coverage */ 1, 1, 5, /* set */ 2, 6, 12, 50, 2, 6, 51, 3, 6, 7});
    const auto ligature = [&](std::initializer_list<uint16_t> glyphs) { const std::vector<uint16_t> g(glyphs); const Ligature l = find_ligature(file, 2, g); return std::pair((int)l.glyph, (int)l.length); };
    check(ligature({5, 6, 7, 8}) == std::pair(51, 3) && ligature({5, 6, 8}) == std::pair(50, 2), "the longest ligature");
    check(ligature({5}).second == 0 && ligature({5, 7}).second == 0 && ligature({6, 5}).second == 0 && ligature({}).second == 0, "no ligature");
    for (size_t size = 0; size < file.size(); size++) find_ligature(std::span(file).first(size), 2, std::vector<uint16_t>{5, 6, 7}); // damaged: must not read beyond the end

    // A strike of 100 pixels per em with a picture for glyph 3 only: 30 bytes, 80 x 60 pixels, 10 to the right of the pen and 50 above the baseline.
    std::vector<uint8_t> font(200, 0);
    const auto put = [&](size_t at, std::initializer_list<uint32_t> words) { std::ranges::copy(big_endian(words), font.begin() + (long)at); };
    put(4, {3, 0, 0, 1});                                      // CBLC at 4: one strike, at 12
    put(12, {0, 56, 0, 24, 0, 1}); font[12 + 45] = 100;        // its index entries are 56 after the table
    put(60, {3, 3, 0, 8, /* index */ 1, 17, 0, 4, 0, 0, 0, 39}); // pictures from 4 on in CBDT
    font[104] = 60; font[105] = 80; font[106] = 10; font[107] = 50; put(109, {0, 30}); // CBDT at 100
    const PictureTables tables{.cblc = 4, .cbdt = 100};
    const PictureGlyph picture = find_picture_glyph(font, tables, 3, 10, 20);
    check(picture.png.size() == 30 && picture.png.data() == font.data() + 113 && picture.box.x == 0.1f && picture.box.y == -0.5f && picture.box.w == 0.8f && picture.box.h == 0.6f, "a picture from CBDT");
    check(find_picture_glyph(font, tables, 4, 10, 20).png.empty() && find_picture_glyph(font, tables, 3, 3, 20).png.empty(), "a glyph without a picture");
    for (size_t size = 0; size < 143; size++) check(find_picture_glyph(std::span(font).first(size), tables, 3, 10, 20).png.empty(), "a damaged font");

    check(is_emoji_by_default(U'🚀') && is_emoji_by_default(U'✅') && is_emoji_by_default(U'🇩') && !is_emoji_by_default(U'❤') && !is_emoji_by_default(U'→') && !is_emoji_by_default(U'中') && !is_emoji_by_default(U'a'), "emoji by default");
    const std::string england = "\U0001F3F4\U000E0067\U000E0062\U000E0065\U000E006E\U000E0067\U000E007F";
    check(next_cluster(england + "x", 0) == england.size() && previous_cluster(england, england.size()) == 0, "the flag of England is one character");
}

} // namespace

int main(int, char **arguments) {
    const std::string root = normal_path(arguments[1]);
    for (const char *part : {"/tree", "/files", "/git", "/picker"}) fs::create_directories(root + part);
    test_paths();
    test_tabs();
    test_field();
    test_emoji();
    test_clipboard();
    test_picker(root + "/picker");
    test_wiki_links(root + "/wiki");
    test_images(root + "/images");
    test_tree(root + "/tree");
    test_files(root + "/files");
    test_session(root);
    test_git(root + "/git");
    test_line_at();
    test_line_diff();
    test_change_marks();
    test_pull(root + "/pull");
    test_note_suggestions(root + "/suggestions");
    test_paths_from_above(root + "/above");
    printf("%s\n", failures ? "models: failed" : "models: ok");
    return failures != 0;
}
