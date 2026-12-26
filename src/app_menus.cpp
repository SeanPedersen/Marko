// Context menus and what only they can do: copying, moving and trashing files.
#include "app.h"
#include "file_clipboard.h"
#include "file_ops.h"
#include "paths.h"

#include <algorithm>

namespace {

constexpr size_t kMaxRecentShown = 6;

} // namespace

void App::open_menu(std::vector<MenuItem> items, float x, float y) {
    menu_ = std::move(items);
    menu_formats_ = false;
    menu_x_ = x;
    menu_y_ = y;
    dirty_ = true;
}

void App::choose_menu_item(size_t index) {
    const std::function<void()> run = index < menu_.size() ? menu_[index].run : nullptr;
    menu_.clear(); // first: the item may open another menu
    if (run) run();
}

void App::open_context_menu(const Hit &hit) {
    if (over_text(hit, mouse_x_, mouse_y_)) return open_text_menu(hit);
    std::vector<MenuItem> items;
    switch (hit.action) {
        case Action::SelectTab:
        case Action::CloseTab: items = tab_menu(hit.index); break;
        case Action::TreeRow:
        case Action::TogglePin: items = tree_menu(tree_.rows()[hit.index]); break;
        case Action::SidebarArea: if (tree_.root().empty() || search_open_) return;
            items = folder_items(tree_.root()); break;
        case Action::FoundName: items = file_items(std::string(search_.by_name()[hit.index].path)); break;
        case Action::FoundContent: items = file_items(std::string(search_.by_content()[hit.index].path)); break;
        default: return;
    }
    open_menu(std::move(items), mouse_x_, mouse_y_);
}

std::vector<App::MenuItem> App::tab_menu(size_t index) {
    const std::string path = tabs_.tabs[index].path;
    return {{"Rename", [this, index] { start_rename(index); }},
            {"Show in file manager", [this, path] { reveal(path); }},
            {"Copy path", [this, path] { if (window_) window_->copy_text(path); }},
            {.label = "Close", .run = [this, index] { close_tab(index); }, .separated = true},
            {.label = "Close others", .run = [this, index] { close_other_tabs(index, false); }, .enabled = tabs_.tabs.size() > 1},
            {.label = "Close to the right", .run = [this, index] { close_other_tabs(index, true); }, .enabled = index + 1 < tabs_.tabs.size()}};
}

std::vector<App::MenuItem> App::tree_menu(const TreeRow &row) {
    const std::string path = row.path;
    std::vector<MenuItem> items = row.directory ? folder_items(path) : file_items(path);
    items.insert(items.begin() + 1, {row.pinned ? "Unpin" : "Pin to top", [this, path] { tree_.toggle_pin(path); tree_changed(); }});
    if (row.directory) items.push_back({.label = "Move to trash", .run = [this, path] { trash(path); }, .separated = true, .danger = true});
    return items;
}

std::vector<App::MenuItem> App::file_items(const std::string &path) {
    const std::string directory(parent_path(path));
    return {{.label = "Open in new tab", .run = [this, path] { open_path(path, true); }, .enabled = is_document(path)},
            {"Show in file manager", [this, path] { reveal(path); }},
            {.label = "Cut", .run = [this, path] { copy_file(path, true); }, .separated = true},
            {"Copy", [this, path] { copy_file(path, false); }},
            {"Paste", [this, directory] { paste_files(directory); }},
            {.label = "Copy name", .run = [this, path] { if (window_) window_->copy_text(std::string(file_name(path))); }, .separated = true},
            {"Copy path", [this, path] { if (window_) window_->copy_text(path); }},
            {.label = "Move to trash", .run = [this, path] { trash(path); }, .separated = true, .danger = true}};
}

std::vector<App::MenuItem> App::folder_items(const std::string &path) {
    const bool root = path == tree_.root();
    std::vector<MenuItem> items{{"New file here", [this, path] { start_new_file(path); }}, {"New board here", [this, path] { create_board(path); }}, {"Show in file manager", [this, path] { reveal(path); }}};
    if (!root) {
        items.push_back({.label = "Cut", .run = [this, path] { copy_file(path, true); }, .separated = true});
        items.push_back({"Copy", [this, path] { copy_file(path, false); }});
    }
    items.push_back({.label = "Paste", .run = [this, path] { paste_files(path); }, .separated = root});
    items.push_back({.label = "Copy path", .run = [this, path] { if (window_) window_->copy_text(path); }, .separated = true});
    return items;
}

void App::open_folder_menu(const Rect &below) {
    std::vector<MenuItem> items;
    for (const std::string &path : store_.data().recent_folders) {
        if (path != tree_.root() && items.size() < kMaxRecentShown) items.push_back({std::string(file_name(path)), [this, path] { open_folder(path); }});
    }
    items.push_back({.label = "Open folder…", .run = [this] { open_picker(true); }, .separated = !items.empty()});
    items.push_back({"Close folder", [this] { close_folder(); }});
    open_menu(std::move(items), below.x, below.y + below.h + px(2));
}

// ---- Files ----

void App::copy_file(const std::string &path, bool cut) {
    if (window_) window_->copy(format_copied_files({{path}, cut}));
}

void App::paste_files(const std::string &directory) {
    if (!window_) return;
    CopiedFiles files = parse_gnome_files(window_->clipboard(kGnomeFilesMime));
    if (files.paths.empty()) files = parse_uri_list(window_->clipboard(kUriListMime), window_->clipboard(kKdeCutMime));
    if (files.paths.empty()) return notify("There are no copied files");
    const bool moves_document = files.cut && std::ranges::any_of(files.paths, [&](const std::string &path) { return is_inside(editor_.path(), path); });
    if (moves_document && editor_.dirty() && !save(false, true)) return;
    std::vector<Transfer> transfers = plan_paste(files.paths, directory, files.cut);
    if (transfers.empty()) return notify("Nothing to paste here");
    tree_.expand(directory);
    std::vector<std::string> command = transfer_command(transfers);
    queue_job({.kind = Job::Kind::Paste, .directory = directory, .command = std::move(command), .transfers = std::move(transfers)});
}

void App::trash(const std::string &path) {
    if (is_inside(editor_.path(), path) && editor_.dirty() && !save(false, true)) return; // so the trash has the latest text
    std::string error;
    if (!trash_file(path, error)) return notify(error);
    bool shown = false;
    for (size_t i = tabs_.tabs.size(); i-- > 0;) {
        if (!is_inside(tabs_.tabs[i].path, path)) continue;
        shown |= i == tabs_.active;
        tabs_.close(i);
    }
    if (shown) show_tab();
    store_.change([path](Session &s) { std::erase_if(s.recent_files, [&](const std::string &file) { return is_inside(file, path); }); });
    tree_.refresh();
    tree_changed();
    arm(Timer::GitStatus, 0);
    notify("Moved to trash");
}
