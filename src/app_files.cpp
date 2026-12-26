// The folder in the sidebar, searching it, and choosing files and folders to open.
#include "app.h"
#include "file_ops.h"
#include "paths.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace {

constexpr size_t kMaxRecentFolders = 6;
constexpr int64_t kSearchDelayMs = 200;
constexpr int kSearchStepMs = 8;

bool is_directory(const std::string &path) {
    std::error_code ec;
    return std::filesystem::is_directory(path, ec);
}

} // namespace

// ---- Folder ----

void App::open_folder(const std::string &path, bool show_sidebar) {
    const std::string root = normal_path(path);
    if (!is_directory(root)) {
        store_.change([path](Session &s) { std::erase(s.recent_folders, path); });
        save_session_soon();
        return notify("The folder no longer exists");
    }
    store_.change([root](Session &s) { touch_recent(s.recent_folders, root, kMaxRecentFolders); });
    show_folder(root);
    change_settings([show_sidebar](Settings &s) { s.sidebar_open = show_sidebar; });
}

void App::show_folder(const std::string &root) {
    remember_session(); // which folders were open in the previous one
    const Session &known = store_.data();
    tree_.open(root, known.expanded, known.pinned, known.sorted_by_time.contains(root));
    sidebar_scroll_ = 0;
    close_search();
    tree_changed();
}

void App::show_folder_of_document() {
    if (!tree_.root().empty() || !has_document()) return;
    if (const std::string directory(parent_path(editor_.path())); is_directory(directory)) show_folder(directory);
}

void App::close_folder() {
    remember_session(); // which folders were open in it
    close_search();
    tree_ = {};
    tree_changed();
    relayout();
}

void App::tree_changed() {
    dirty_ = true;
    update_watch();
    save_session_soon();
    arm(Timer::GitStatus, 0);
}

void App::folder_changed() {
    apply_moves();
    tree_.refresh();
    check_deleted();
    update_watch();
    arm(Timer::GitStatus, 0);
    dirty_ = true;
}

void App::toggle_sort() {
    tree_.toggle_sort();
    store_.change([root = tree_.root(), by_time = tree_.sorted_by_time()](Session &s) { if (by_time) s.sorted_by_time.insert(root); else s.sorted_by_time.erase(root); });
    tree_changed();
}

void App::open_tree_row(size_t index, bool new_tab) {
    if (index >= tree_.rows().size()) return;
    const TreeRow row = tree_.rows()[index]; // toggling replaces the list
    if (row.document) return open_path(row.path, new_tab);
    if (!row.directory || new_tab) return;
    tree_.toggle(row.path);
    tree_changed();
}

void App::start_new_file(const std::string &directory) {
    close_search();
    tree_.expand(directory);
    tree_changed();
    new_file_directory_ = directory;
    field(Field::NewFile).set("");
    focus(Field::NewFile);
}

void App::create_new_file(std::string name) {
    if (name.empty()) return;
    if (name.contains('/') || name == "." || name == "..") return notify("That is not a file name");
    if (!name.contains('.')) name += ".md";
    const std::string path = join_path(new_file_directory_, name);
    std::string error;
    if (!create_file(path, error)) return notify(error);
    tree_.refresh();
    tree_changed();
    open_path(path, false);
}

// ---- Search ----

void App::open_search() {
    if (tree_.root().empty()) return;
    if (!settings().sidebar_open) change_settings([](Settings &s) { s.sidebar_open = true; });
    search_open_ = true;
    TextField &query = field(Field::Search);
    query.select(0, query.text.size());
    focus(Field::Search);
}

void App::search_for(const std::string &query) {
    open_search();
    field(Field::Search).set(query);
    search_changed();
}

void App::close_search() {
    search_open_ = false;
    field(Field::Search).set("");
    if (field_ == Field::Search) field_ = Field::None;
    search_.start({}, {});
    searched_.clear();
    disarm(Timer::Search);
    dirty_ = true;
}

void App::search_changed() {
    sidebar_scroll_ = 0;
    arm(Timer::Search, kSearchDelayMs);
}

void App::continue_search() {
    const std::string &query = field(Field::Search).text;
    if (query != searched_) search_.start(tree_.root(), searched_ = query);
    search_.step(kSearchStepMs);
    if (search_.running()) arm(Timer::Search, 0);
    dirty_ = true;
}

// ---- Choosing files and folders ----

void App::open_picker(bool for_folders) {
    settings_open_ = false;
    picker_.open(for_folders, tree_.root().empty() ? working_directory() : tree_.root());
    picker_scroll_ = 0;
    field(Field::Picker).set("");
    focus(Field::Picker);
}

void App::enter_picker_directory(const std::string &directory) {
    picker_.enter(directory);
    picker_scroll_ = 0;
    field(Field::Picker).set("");
    dirty_ = true;
}

void App::choose_picker_entry(size_t index) {
    const std::string path = picker_.path_of(index);
    if (path.empty()) { if (picker_.for_folders()) accept_picker(); return; }
    if (picker_.entries()[index].directory) return enter_picker_directory(path);
    field_ = Field::None;
    open_path(normal_path(path), true);
}

void App::accept_picker() {
    field_ = Field::None;
    open_folder(picker_.directory());
}

bool App::picker_key(const Event &e) {
    constexpr int kPage = 10;
    const int by = e.key == kKeyUp ? -1 : e.key == kKeyDown ? 1 : e.key == kKeyPageUp ? -kPage : e.key == kKeyPageDown ? kPage : 0;
    if (by) {
        picker_.move_selection(by);
        const float row = px(kPickerRowHeight), y = (float)picker_.selected() * row, visible = px(kPickerListHeight);
        picker_scroll_ = std::clamp(picker_scroll_, y + row - visible, std::max(y, y + row - visible));
        return true;
    }
    if (e.key != kKeyBackspace || !field(Field::Picker).text.empty()) return false;
    enter_picker_directory(std::string(parent_path(picker_.directory())));
    return true;
}
