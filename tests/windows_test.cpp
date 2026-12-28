// Checks the Windows implementations behind src/platform, on Windows or under Wine. Usage: windows_test.exe EMPTY_DIRECTORY
#include "../src/file_ops.h"
#include "../src/file_store.h"
#include "../src/file_tree.h"
#include "../src/paths.h"
#include "../src/picker.h"
#include "../src/platform/file_watch.h"
#include "../src/platform/files.h"
#include "../src/platform/mapped_file.h"
#include "../src/platform/process.h"
#include "../src/platform/system.h"
#include "../src/platform/windows/win.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const char *what, const std::string &details = {}) { // `details` by reference: they are only complete once `ok` is known
    if (!ok) failures++;
    printf("%s %s%s\n", ok ? "ok  " : "FAIL", what, ok || details.empty() ? "" : (": " + details.substr(0, 300)).c_str());
    fflush(stdout);
}
void put(const std::string &path, const std::string &text) { std::ofstream(fs::path(wide(path)), std::ios::binary) << text; }
std::string get(const std::string &path) { std::ostringstream out; out << std::ifstream(fs::path(wide(path)), std::ios::binary).rdbuf(); return out.str(); }

void test_paths() {
    check(parent_path("C:/a.md") == "C:/" && parent_path("C:/") == "C:/" && parent_path("C:/a/b") == "C:/a" && file_name("C:/a.md") == "a.md" && file_name("C:/") == "C:/", "drive letters");
    check(parent_path("//server/share/a.md") == "//server/share" && parent_path("//server/share") == "//server/share" && is_root("//server/share") && !is_root("//server/share/a"), "network folders");
    check(is_absolute("C:/a") && is_absolute("C:\\a") && !is_absolute("a/b") && !is_absolute("C:a") && join_path("C:/", "a") == "C:/a", "absolute paths");
    check(is_network_path("//evil/x.png") && is_network_path("\\\\evil\\x.png") && is_network_path("/\\evil/x") && !is_network_path("/a") && !is_network_path("C:/a"), "network addresses are recognized");
    check(shortened_path("C:/Users/me/a.md") == "C:/U/me/" && shortened_path("C:/a.md") == "C:/", "shortened path", shortened_path("C:/Users/me/a.md"));
    check(is_valid_file_name("ä b.md") && !is_valid_file_name("a:b.md") && !is_valid_file_name("a\\b") && !is_valid_file_name("a?") && !is_valid_file_name(".."), "file names");
}

void test_files(const std::string &root) {
    const std::string note = root + "/ä note.md", other = root + "/日本.md";
    std::string error;
    size_t hash = 0;
    check(create_file(note, error) && !create_file(note, error) && error.contains("already exists"), "create", error);
    check(write_text_file(note, "one", {}, hash, error) && get(note) == "one" && write_text_file(note, "two", {}, hash, error) && get(note) == "two", "save and replace", error);
    check(std::distance(fs::directory_iterator(root), {}) == 1, "no temporary files are left");
    TextFile file;
    check(read_text_file(note, file, error) && file.text == "two" && file.hash == hash, "read", error);
    put(other, "x");
    check(!rename_file(note, other, error) && get(other) == "x" && error.contains("already exists"), "rename never overwrites", error);
    check(rename_file(note, root + "/Ä Note.md", error) && fs::directory_entry(fs::path(wide(root + "/Ä Note.md"))).exists(), "rename only changes the case", error);
    const MappedFile mapped(other);
    check(mapped.size() == 1 && mapped.data()[0] == 'x' && !MappedFile(root + "/missing").data(), "mapped file");
    FileTree tree;
    tree.open(root, {}, {}, false);
    check(tree.rows().size() == 2 && std::ranges::all_of(tree.rows(), [&](const TreeRow &row) { return row.path.starts_with(root + "/") && !row.path.contains('\\'); }), "tree has portable paths");
    Picker picker;
    picker.open(false, root);
    picker.filter(narrow(native_path(root + "/日")));
    check(picker.entries().size() == 1 && picker.path_of(0) == other, "typed path with backslashes");
    check(normal_path(narrow(native_path(root + "/x/../日本.md"))) == other, "normal path");
}

void test_trash(const std::string &root) {
    std::string error;
    put(root + "/gone.md", "x");
    check(trash_file(root + "/gone.md", error) && !present(root + "/gone.md"), "trash", error);
}

int run(Process &process, const std::string &directory, const std::vector<std::string> &command) {
    if (!process.start(directory, command)) return -1;
    while (!process.finished()) { Waitable output{process.handle()}; wait_until_ready(output); }
    return process.exit_code();
}

void test_process(const std::string &root, const std::string &self) {
    Process process;
    const std::vector<std::string> arguments{self, "--echo", "a b", "", "say \"hi\"", "C:\\dir\\", "\\\"", "ä 日本", "$(x) %PATH% & |"};
    std::string expected;
    for (size_t i = 2; i < arguments.size(); i++) expected += "[" + arguments[i] + "]";
    check(run(process, root, arguments) == 7 && process.output() == expected, "arguments arrive unchanged", process.output());
    check(run(process, root, {self, "--much"}) == 0 && process.output().size() == 300000, "long output");
    check(run(process, root, {"no-such-program"}) == -1 && !process.running(), "missing program");
    fs::create_directories(fs::path(wide(root + "/into")));
    fs::create_directories(fs::path(wide(root + "/dir/sub")));
    put(root + "/keep ä.md", "keep");
    put(root + "/dir/sub/x.md", "deep");
    check(run(process, root, transfer_command(plan_paste({root + "/keep ä.md", root + "/dir"}, root, false))) == 0 && get(root + "/keep ä copy.md") == "keep" && get(root + "/dir copy/sub/x.md") == "deep", "copy gets a free name", process.output());
    check(run(process, root, transfer_command(plan_paste({root + "/keep ä.md", root + "/dir"}, root + "/into", true))) == 0 && get(root + "/into/keep ä.md") == "keep" && get(root + "/into/dir/sub/x.md") == "deep" && !present(root + "/keep ä.md") && !present(root + "/dir"), "move");
    put(root + "/a.md", "a");
    put(root + "/b.md", "b");
    const std::vector<Transfer> onto_another{{root + "/a.md", root + "/b.md", true}};
    check(run(process, root, transfer_command(onto_another)) == 1 && get(root + "/b.md") == "b" && get(root + "/a.md") == "a", "a transfer never overwrites");
}

FileWatch::Changes changes_after(FileWatch &watch, const std::function<void()> &change) {
    constexpr DWORD kQuietMs = 300;
    change();
    FileWatch::Changes all;
    while (true) {
        const HANDLE handle = (HANDLE)watch.handle();
        const DWORD result = MsgWaitForMultipleObjectsEx(1, &handle, kQuietMs, QS_ALLINPUT, MWMO_ALERTABLE);
        if (result == WAIT_TIMEOUT) return all;
        if (result != WAIT_OBJECT_0) continue;
        const FileWatch::Changes some = watch.read();
        all.file |= some.file;
        all.folders |= some.folders;
        all.moved.insert(all.moved.end(), some.moved.begin(), some.moved.end());
    }
}

void test_watch(const std::string &root) {
    const std::string note = root + "/ä.md", sub = root + "/sub";
    std::string error;
    size_t hash = 0;
    fs::create_directories(fs::path(wide(sub)));
    put(note, "1");
    FileWatch watch;
    watch.watch(note, {sub});
    check(changes_after(watch, [&] { put(note, "2"); }).file, "a write is noticed");
    check(changes_after(watch, [&] { write_text_file(note, "3", {}, hash, error); }).file, "a replaced file is noticed");
    const auto elsewhere = changes_after(watch, [&] { put(sub + "/new.md", "x"); });
    check(!elsewhere.file && elsewhere.folders, "a new file in a shown folder");
    const auto moved = changes_after(watch, [&] { rename_file(note, root + "/b.md", error); });
    check(moved.moved.size() == 1 && moved.moved[0].first == note && moved.moved[0].second == root + "/b.md", "a rename is followed");
    watch.watch(note, {});
    check(!changes_after(watch, [&] { put(sub + "/newer.md", "x"); }).folders, "folders are no longer watched when closed");
}

} // namespace

int main(int argc, char **argv) {
    if (const auto done = start_platform(argc, argv)) return *done;
    if (argc > 2 && strcmp(argv[1], "--echo") == 0) { for (int i = 2; i < argc; i++) printf("[%s]", argv[i]); return 7; }
    if (argc > 1 && strcmp(argv[1], "--much") == 0) { for (int i = 0; i < 100000; i++) printf("abc"); return 0; }
    const std::string root = normal_path(argv[1]);
    for (const char *part : {"/files", "/trash", "/process", "/watch"}) fs::create_directories(fs::path(wide(root + part)));
    test_paths();
    test_files(root + "/files");
    test_process(root + "/process", portable_path([] { std::wstring path(MAX_PATH, L'\0'); path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH)); return path; }()));
    test_watch(root + "/watch");
    test_trash(root + "/trash");
    printf("windows: %d failed\n", failures);
    return failures != 0;
}
