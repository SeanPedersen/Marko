// Opening, leaving and saving documents, the tabs that hold them, and what is remembered between runs.
#include "app.h"
#include "file_ops.h"
#include "file_store.h"
#include "paths.h"
#include "platform/system.h"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace {

constexpr size_t kMaxRecentFiles = 9;

} // namespace

// ---- Leaving and saving ----

bool App::load(const std::string &path, std::string &error) {
    std::string reason;
    if (editor_.begin_editing(path, reason)) { read_only_reason_.clear(); return true; }
    if (!editor_.open(path, error)) return false;
    read_only_reason_ = std::move(reason);
    return true;
}

void App::leave_document(std::function<void()> next, bool ask) {
    finish_board_input();
    after_leave_ = std::move(next);
    dirty_ = true;
    if (editing() && editor_.on_disk() && !editor_.source().empty() && !file_exists(editor_.path())) dialog_ = Dialog::Deleted;
    else if (!editor_.dirty()) finish_leave();
    else if (ask) dialog_ = Dialog::Unsaved;
    else if (save(false, true)) finish_leave();
    else if (dialog_ == Dialog::None) dialog_ = Dialog::Unsaved; // it could not be written
}

void App::finish_leave() {
    disarm(Timer::Autosave);
    dialog_ = Dialog::None;
    dirty_ = true;
    if (const auto next = std::exchange(after_leave_, {})) next();
}

void App::discard_edits() {
    reset_board();
    std::string error;
    if (!file_exists(editor_.path()) || !load(editor_.path(), error)) editor_.close();
}

// Buttons: 0 keeps the edits, 1 drops them, 2 decides later.
void App::answer_dialog(size_t button) {
    const Dialog dialog = std::exchange(dialog_, Dialog::None);
    dirty_ = true;
    if (dialog == Dialog::Revert) return button == 1 ? revert() : (void)0;
    if (dialog == Dialog::CreateNote) return button == 0 ? create_missing_note() : (void)0;
    if (dialog == Dialog::DeleteCard || dialog == Dialog::DeleteColumn) {
        const CardPlace place = board_.deleting;
        if (button == 1) edit_board([&](std::string_view source) { return dialog == Dialog::DeleteCard ? delete_card(source, place) : delete_column(source, place.column); });
        return;
    }
    if (button == 2) { after_leave_ = {}; return; }
    if (button == 0) { if (save(dialog == Dialog::Conflict, true)) finish_leave(); return; }
    if (!after_leave_) return reload();
    discard_edits();
    finish_leave();
}

// A file that has disappeared is only written again when the user asks for it.
bool App::save(bool overwrite, bool by_user) {
    store_card();
    disarm(Timer::Autosave);
    dirty_ = true;
    if (!editing()) return true;
    const std::string path = editor_.path();
    const bool exists = file_exists(path);
    if (editor_.on_disk() && !exists && !by_user) { check_deleted(); return false; }
    if (!editor_.dirty() && exists) return true;
    std::string error;
    switch (editor_.save(overwrite, error)) {
        case Editor::SaveResult::Saved:
            if (Tab *tab = tabs_.current()) tab->deleted = false;
            arm(Timer::GitStatus, 0);
            if (!exists) store_.change([path](Session &s) { touch_recent(s.recent_files, path, kMaxRecentFiles); });
            return true;
        case Editor::SaveResult::ChangedOnDisk: dialog_ = Dialog::Conflict; return false;
        case Editor::SaveResult::Failed: notify(error); return false; // tried again after the next edit
    }
    return false;
}

void App::reload() {
    const std::string path = editor_.path();
    const float position = scroll_;
    const uint32_t caret = editor_.focus;
    std::string error;
    if (!file_exists(path)) return;
    reset_board();
    if (!load(path, error)) return notify(error);
    editor_.set_caret(std::min(caret, (uint32_t)editor_.doc.text.size()), false);
    images_.clear();
    sync(false);
    scroll_to(position, false);
}

void App::file_changed() {
    if (!editing()) return reload();
    if (!editor_.changed_on_disk()) return; // our own save
    store_card();
    if (editor_.dirty()) { dialog_ = Dialog::Conflict; dirty_ = true; return; }
    reload();
}

// ---- Tabs ----

void App::park_tab() {
    Tab *tab = tabs_.current();
    if (!tab || tab->path != editor_.path()) return;
    tab->scroll = scroll_ / scale_;
    tab->parked = editor_.park();
}

void App::show_tab() {
    close_suggestions();
    dismissed_link_ = kNone;
    reset_board();
    board_as_text_ = false;
    set_committed({}); // of the previous document
    images_.clear();
    folded_.clear();
    drag_ = drag_ == Drag::Tab ? drag_ : Drag::None;
    find_open_ = false;
    field_ = Field::None;
    scroll_ = scroll_target_ = outline_scroll_ = home_scroll_ = 0;
    std::string error;
    Tab *tab = tabs_.current();
    if (tab && !load(tab->path, error)) {
        notify(error);
        tabs_.close(tabs_.active);
        tabs_.take_closed();
        return show_tab();
    }
    if (!tab) {
        editor_.close();
        read_only_reason_.clear();
        sync(false);
    } else {
        editor_.restore(std::exchange(tab->parked, {}));
        sync(false);
        scroll_to(tab->scroll * scale_, false);
        const std::string path = tab->path;
        tab->deleted = false;
        if (file_exists(path)) store_.change([path](Session &s) { touch_recent(s.recent_files, path, kMaxRecentFiles); });
    }
    if (window_) window_->set_title(tab ? tab_title(*tab) + " - Marko" : "Marko");
    update_watch();
    save_session_soon();
    refresh_committed();
    show_folder_of_document();
}

void App::switch_to(std::function<void()> change) {
    leave_document([this, change = std::move(change)] {
        park_tab();
        change();
        show_tab();
    });
}

void App::open_path(const std::string &path, bool new_tab, const std::string &anchor) {
    if (const Tab *tab = tabs_.current(); tab && tab->path == path) return go_to_anchor(anchor);
    leave_document([this, path, new_tab, anchor] {
        park_tab();
        tabs_.open(path, new_tab);
        show_tab();
        go_to_anchor(anchor);
    });
}

void App::open_recent(const std::string &path) {
    if (file_exists(path)) return open_path(path, true);
    store_.change([path](Session &s) { std::erase(s.recent_files, path); });
    save_session_soon();
    notify("The file no longer exists");
}

// The file itself appears once something has been typed.
void App::new_document() {
    const std::string directory = working_directory();
    std::string path = join_path(directory, free_name(directory, "Untitled", ".md"));
    for (int number = 2; tabs_.find(path) != TabList::kHome || file_exists(path); number++) path = join_path(directory, "Untitled " + std::to_string(number) + ".md");
    open_path(path, true);
}

void App::reopen_tab() {
    std::string path = tabs_.take_closed();
    while (!path.empty() && !file_exists(path)) path = tabs_.take_closed();
    if (!path.empty()) open_path(path, true);
}

void App::close_tab(size_t index) {
    if (index != tabs_.active) {
        tabs_.close(index);
        dirty_ = true;
        return save_session_soon();
    }
    leave_document([this, index] {
        tabs_.close(index);
        show_tab();
    });
}

void App::close_other_tabs(size_t index, bool only_right) {
    const auto close = [this, index, only_right] {
        for (size_t i = tabs_.tabs.size(); i-- > index + 1;) tabs_.close(i);
        for (size_t i = only_right ? 0 : index; i-- > 0;) tabs_.close(i);
        dirty_ = true;
        save_session_soon();
    };
    const bool stays = !has_document() || tabs_.active == index || (only_right && tabs_.active < index);
    if (stays) return close();
    switch_to([this, index, close] {
        tabs_.active = index;
        close();
    });
}

std::string App::tab_title(const Tab &tab) const { return std::string(file_name(tab.path)); }

void App::start_rename(size_t index) {
    if (index >= tabs_.tabs.size()) return;
    renaming_tab_ = index;
    focus(Field::Rename);
    const std::string name(file_name(tabs_.tabs[index].path));
    field(Field::Rename).set(name);
    field(Field::Rename).select(0, file_stem(name).size());
}

void App::rename_tab(size_t index, std::string name) {
    if (index >= tabs_.tabs.size() || name.empty()) return;
    const std::string from = tabs_.tabs[index].path, old_name(file_name(from));
    if (file_stem(name).size() == name.size()) name += old_name.substr(file_stem(old_name).size()); // keeps the extension
    if (name == old_name) return;
    if (!is_valid_file_name(name)) return notify("That is not a file name");
    const std::string to = join_path(parent_path(from), name);
    std::string error;
    if (index == tabs_.active && editor_.dirty() && !save(false, true)) return;
    if (!file_exists(from) ? file_exists(to) : !rename_file(from, to, error)) return notify(error.empty() ? "\"" + name + "\" already exists" : error);
    follow_move(from, to);
}

void App::follow_move(const std::string &from, const std::string &to) {
    const std::string shown = editor_.path();
    tabs_.moved(from, to);
    tree_.moved(from, to);
    tree_.refresh();
    store_.change([from, to](Session &s) {
        for (auto *paths : {&s.recent_files, &s.recent_folders}) for (std::string &path : *paths) if (auto next = moved_path(path, from, to)) path = std::move(*next);
    });
    if (const auto next = moved_path(shown, from, to); next && has_document()) {
        editor_.set_path(*next);
        if (std::filesystem::path(shown).extension() != std::filesystem::path(*next).extension() && !editor_.dirty()) reload(); // may be parsed differently
        if (window_) window_->set_title(tab_title(*tabs_.current()) + " - Marko");
    }
    update_watch();
    save_session_soon();
    dirty_ = true;
}

void App::apply_moves() {
    for (const auto &[from, to] : std::exchange(moves_, {})) if (!file_exists(from) && file_exists(to)) follow_move(from, to); // otherwise it was a backup
}

void App::check_deleted() {
    for (size_t i = 0; i < tabs_.tabs.size(); i++) {
        Tab &tab = tabs_.tabs[i];
        const bool deleted = (i == tabs_.active ? editor_.on_disk() || !editing() : tab.parked.on_disk) && !file_exists(tab.path);
        if (deleted && !tab.deleted) notify("\"" + tab_title(tab) + "\" was deleted");
        if (deleted != tab.deleted) dirty_ = true;
        tab.deleted = deleted;
    }
}

// ---- Surroundings ----

std::string App::working_directory() const {
    if (!tree_.root().empty()) return tree_.root();
    return editor_.path().empty() ? home_directory() : std::string(parent_path(editor_.path()));
}

void App::open_requested() {
    while (dialog_ == Dialog::None && !requested_.empty()) {
        const std::string target = normal_path(requested_.front());
        requested_.erase(requested_.begin());
        menu_.clear();
        settings_open_ = false;
        if (std::error_code ec; std::filesystem::is_directory(target, ec)) open_folder(target);
        else open_path(target, true);
    }
}

void App::update_watch() {
    if (!window_) return;
    const std::string open_folder = tree_.root(), document_folder(parent_path(editor_.path()));
    const std::string git = find_git_directory(open_folder), document_git = is_inside(document_folder, open_folder) && !git.empty() ? git : find_git_directory(document_folder);
    git_directories_ = git_state_directories(git);
    if (document_git != git) git_directories_.append_range(git_state_directories(document_git));
    std::vector<std::string> folders = tree_.visible_directories();
    folders.append_range(repository_folders_);
    folders.append_range(git_directories_);
    watch_.watch(editor_.path(), std::move(folders));
}

// ---- Session ----

void App::restore_session(bool show_sidebar, const std::string &file) {
    const Session saved = store_.data();
    for (size_t i = 0; i < saved.tabs.size(); i++) {
        const SavedTab &tab = saved.tabs[i];
        if (!file_exists(tab.path)) continue;
        if (i == saved.active_tab) tabs_.active = tabs_.tabs.size();
        tabs_.tabs.push_back({.path = tab.path, .parked = {.caret = (size_t)tab.caret, .on_disk = true}, .scroll = tab.scroll});
    }
    if (!file.empty()) tabs_.open(file, true);
    if (!saved.folder.empty()) open_folder(saved.folder, show_sidebar || saved.settings.sidebar_open);
    show_tab();
}

// Only when the program ends, so resizing never writes anything. A window that was not resized leaves alone what another one saved.
void App::remember_window_size() {
    if (!window_) return;
    const WindowSize size = window_->size_to_restore();
    if (size != store_.data().window) store_.change([size](Session &s) { s.window = size; });
}

void App::remember_session() {
    if (!tree_.root().empty()) store_.change([root = tree_.root(), expanded = tree_.expanded(), pinned = tree_.pinned()](Session &s) {
        const auto replace = [&](auto &saved, const auto &current) { // other folders may belong to other windows
            std::erase_if(saved, [&](const std::string &path) { return is_inside(path, root); });
            for (const std::string &path : current) if (is_inside(path, root)) saved.insert(path);
        };
        replace(s.expanded, expanded);
        replace(s.pinned, pinned);
    });
    std::vector<SavedTab> saved;
    for (size_t i = 0; i < tabs_.tabs.size(); i++) {
        const Tab &tab = tabs_.tabs[i];
        const bool active = i == tabs_.active;
        saved.push_back({tab.path, active ? editor_.caret_source() : tab.parked.caret, active ? scroll_ / scale_ : tab.scroll});
    }
    const uint32_t active = has_document() ? (uint32_t)tabs_.active : UINT32_MAX;
    store_.change([saved = std::move(saved), active, folder = tree_.root()](Session &s) {
        s.folder = folder;
        s.tabs = saved;
        s.active_tab = active;
    });
}
