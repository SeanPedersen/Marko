// Application state and input handling. The app*.cpp files change it, the view*.cpp files draw it.
#pragma once
#include "board_view.h"
#include "change_marks.h"
#include "editor.h"
#include "file_ops.h"
#include "file_tree.h"
#include "folder_search.h"
#include "font.h"
#include "git.h"
#include "icons.h"
#include "images.h"
#include "layout.h"
#include "note_suggestions.h"
#include "picker.h"
#include "platform/file_watch.h"
#include "platform/print_dialog.h"
#include "platform/process.h"
#include "platform/window.h"
#include "session.h"
#include "tabs.h"
#include "text_field.h"
#include "theme.h"

#include <array>
#include <functional>
#include <initializer_list>
#include <optional>
#include <set>
#include <string>
#include <vector>

enum class Action : uint8_t {
    None, Blocked, // Blocked: covers what lies below without doing anything
    Outline, Find, Theme, Minimize, Maximize, Close, Heading, Fold, Link, Task, Command, FocusField, Replace, ReplaceAll, DialogButton,
    Home, SelectTab, CloseTab, NewTab, Back, Forward, Reveal, Print, Toolbar, ResetZoom, Settings, CloseSettings, Setting,
    RecentFile, RecentFolder, ForgetFile, ForgetFolder,
    Sidebar, SidebarArea, SidebarEdge, TreeRow, TogglePin, SortTree, SearchTree, NewTreeFile, FolderMenu, FoundName, FoundContent,
    PickFile, PickFolder, PickerEntry, PickerUp, PickerAccept, ClosePicker,
    NewBoard, BoardText, Card, CardText, CardLink, CardDetails, CloseCard, DeleteCard, NewCard, NewCardOnTop, NewColumn, CollapseColumn, DeleteColumn,
    SaveLink, MenuItem, CloseMenu, StartCommit, StartCommitAndPush, Commit, Revert, CancelField, Pull, Push, Suggestion,
    ShowChange, NextChange, PreviousChange, RevertChange, ClosePeek,
};

enum class Command : uint8_t {
    Bold, Italic, Strike, Code, Heading1, Heading2, Heading3, Bullet, Numbered, Task, Quote, CodeBlock, Table, Rule,
    RowAbove, RowBelow, DeleteRow, ColumnLeft, ColumnRight, DeleteColumn, AlignLeft, AlignCenter, AlignRight, Link, Count
};

enum class Field : uint8_t { None, Query, Replacement, Rename, Search, NewFile, Picker, Commit, NewCard, NewColumn, CardTitle, Link, Count }; // which text field takes the keyboard

struct Hit { Action action = Action::None; uint32_t index = 0; Rect rect; std::string_view tip; }; // clickable area of the last frame

class App {
public:
    App(Fonts &fonts, Window *window) : fonts_(fonts), window_(window) {} // window is null when rendering off-screen

    const WindowSize &load_session(); // before the window opens, which needs the size
    bool start(const std::string &path, std::string &error); // a file, a folder, or empty for the last session
    void finish();                                           // before the program ends
    void resize(int width, int height, float scale);
    void handle(const Event &event);
    std::array<Waitable, 3> waitables() const;
    void on_ready(std::span<const Waitable> ready);
    void tick(int64_t now); // scroll animation and timers
    int wait_ms(int64_t now) const; // until the next tick is needed; -1: no timer is running
    void draw(Canvas &canvas);

    void set_theme(size_t index);
    void toggle_dark();
    bool dirty() const { return dirty_; }
    bool should_quit() const { return quit_; }

private:
    enum class Dialog : uint8_t { None, Unsaved, Conflict, Deleted, Revert, DeleteCard, DeleteColumn, CreateNote };
    enum class Timer : uint8_t { Notice, Tooltip, Autosave, SessionSave, FileReload, FolderRefresh, Search, GitStatus, Suggestions, Count };
    enum class Drag : uint8_t { None, Select, Scrollbar, Tab, Sidebar, Card, Field };
    enum class SelectUnit : uint8_t { Character, Word, Line }; // what one, two and three clicks select and dragging then adds
    static constexpr size_t kNone = SIZE_MAX;
    struct MenuItem { std::string label; std::function<void()> run; bool enabled = true, separated = false, danger = false; std::string_view shortcut = {}; }; // separated: a line above it
    struct Job { // an external program and what to do when it ends
        enum class Kind : uint8_t { Status, Commit, Push, PushEarlier, Fetch, Merge, Revert, Paste, Committed } kind = Kind::Status; // PushEarlier: commits made before, rather than the one just made; Committed: reads the last version of `path`
        std::string directory;
        std::vector<std::string> command;
        std::vector<Transfer> transfers = {}; // of a paste
        std::string path = {};
    };

    // app.cpp: lifecycle, geometry, scrolling and timers
    void relayout();
    void scroll_to(float y, bool animate);
    void arm(Timer timer, int64_t delay_ms);
    void disarm(Timer timer) { timers_[(size_t)timer] = 0; }
    bool armed(Timer timer) const { return timers_[(size_t)timer] != 0; }
    bool held_back(Timer timer) const;
    void fire(Timer timer);
    void notify(std::string text);
    void save_session_soon();
    const Settings &settings() const { return store_.data().settings; }
    void change_settings(const std::function<void(Settings &)> &change);
    void choose_setting(uint32_t row, uint32_t option);
    void zoom_by(float factor);
    float px(float logical) const { return logical * scale_; }
    const Theme &theme() const { return kThemes[settings().theme % kThemes.size()]; }
    bool has_document() const { return tabs_.active != TabList::kHome; }
    bool editing() const { return editor_.editing(); }
    float sidebar_width() const;
    // The part of the window that the sidebar does not cover. Text is placed by columns(), whatever covers its margins.
    float content_left() const { return settings().sidebar_right ? 0 : sidebar_width(); }
    float content_right() const { return (float)width_ - (settings().sidebar_right ? sidebar_width() : 0); }
    float content_top() const;
    float viewport_height() const { return (float)height_ - content_top(); }
    struct Columns { float text_x = 0, text_width = 0, outline_x = 0, outline_width = 0; };
    Columns columns() const; // the outline has no width while it is hidden
    float max_scroll() const;
    float to_text_x(float x) const { return board_.open ? x - board_.x : x; }
    float to_text_y(float y) const { return board_.open ? y - board_.y : y - content_top() - px(kPagePadding) + scroll_; }
    bool toolbar_visible() const { return settings().toolbar_open && editing() && !showing_board(); }
    float block_y(size_t block) const { return layout_.blocks[block].y; }
    size_t current_heading() const;

    // app_input.cpp: pointer and keyboard
    void press(const Event &event);
    void drag(const Event &event);
    void drag_tab(const Event &event);
    void hover(const Event &event);
    void hide_tooltip();
    void wheel(const Event &event);
    void run(const Hit &hit);
    uint32_t resize_edge(float x, float y) const;
    const Hit *hit_at(float x, float y) const;
    bool opens_link(const Hit &hit, bool ctrl) const { return hit.action == Action::Link && (ctrl || !board_.open || board_.open->window); } // a card edited in its place is mostly there to be edited
    void key(const Event &event);
    bool shortcut(const Event &event);
    void reading_key(const Event &event);
    TextField &field(Field which) { return fields_[(size_t)which]; }
    void focus(Field which);
    void blur(); // drops what was being typed, except in the find bar
    bool field_key(const Event &event);
    void field_changed();
    void submit_field(bool shift);
    void cancel_field();
    void select_range(TextRange range);
    void extend_selection(uint32_t offset);
    void press_field(const Event &event, const Hit &hit, SelectUnit unit);
    void drag_field(const Event &event);
    size_t field_offset_at(Field which, float x); // `x`: from the left edge of the field
    uint32_t count_click(const Event &event);
    void finish_click(const Event &e);

    // app_find.cpp
    void open_find(Field which);
    void close_find();
    void update_matches();
    void show_match(size_t index);
    void show_first_match();
    void replace_match();
    void replace_all();
    void follow_link(const std::string &href, bool new_tab = false);
    void go_to_anchor(std::string_view anchor);
    void offer_note(const std::string &target, bool new_tab); // one that a link names but does not exist
    void create_missing_note();

    // app_suggestions.cpp
    void open_suggestions();
    void continue_suggestions();
    void update_suggestions();
    void close_suggestions();
    void choose_suggestion(size_t index);
    bool suggestion_key(const Event &event);
    void draw_suggestions(Canvas &canvas);

    // app_tabs.cpp: opening, leaving and saving documents
    bool load(const std::string &path, std::string &error); // for editing, or read-only if saving could damage the file
    void leave_document(std::function<void()> next, bool ask = false); // runs `next` once nothing can be lost any more
    void finish_leave();
    void discard_edits();
    void answer_dialog(size_t button);
    bool save(bool overwrite, bool by_user);
    void reload();
    void file_changed(); // the file on disk was written, possibly by us
    void park_tab();
    void show_tab();
    void switch_to(std::function<void()> change); // `change` picks the next tab
    void open_path(const std::string &path, bool new_tab, const std::string &anchor = {});
    void open_recent(const std::string &path);
    void new_document();
    void reopen_tab();
    void close_tab(size_t index);
    void close_other_tabs(size_t index, bool only_right);
    void start_rename(size_t index);
    void rename_tab(size_t index, std::string name);
    void follow_move(const std::string &from, const std::string &to); // tabs keep pointing at a renamed file
    void apply_moves();
    void check_deleted();
    std::string working_directory() const; // for new files
    void open_requested(); // from outside, once no dialog is open
    void update_watch();
    void restore_session(bool show_sidebar, const std::string &file = {}); // `file` is shown in a tab of its own
    void remember_session();
    void remember_window_size();
    std::string tab_title(const Tab &tab) const;

    // app_files.cpp: the sidebar and choosing what to open
    void open_folder(const std::string &path, bool show_sidebar = true);
    void show_folder(const std::string &root);
    void show_folder_of_document(); // unless a folder is open already
    void close_folder();
    void tree_changed();   // by the user
    void folder_changed(); // on disk
    void toggle_sort();
    void open_tree_row(size_t index, bool new_tab);
    void start_new_file(const std::string &directory);
    void create_new_file(std::string name);
    void open_search();
    void close_search();
    void search_for(const std::string &query);
    void search_changed();
    void continue_search();
    bool picking() const { return field_ == Field::Picker; }
    void open_picker(bool for_folders);
    void enter_picker_directory(const std::string &directory);
    void choose_picker_entry(size_t index);
    void accept_picker();
    bool picker_key(const Event &event);

    // app_menus.cpp
    void open_menu(std::vector<MenuItem> items, float x, float y);
    void choose_menu_item(size_t index);
    void open_context_menu(const Hit &hit);
    void open_folder_menu(const Rect &below);
    std::vector<MenuItem> tab_menu(size_t index);
    std::vector<MenuItem> tree_menu(const TreeRow &row);
    std::vector<MenuItem> file_items(const std::string &path);
    std::vector<MenuItem> folder_items(const std::string &path);
    void copy_file(const std::string &path, bool cut);
    void paste_files(const std::string &directory);
    void trash(const std::string &path);

    // app_print.cpp
    bool can_print() const;
    void print();
    void update_print();
    void show_pdf();

    // app_text_menu.cpp
    std::string selected_text();
    void copy_selection();
    void cut_selection();
    bool over_text(const Hit &hit, float x, float y) const;
    void open_text_menu(const Hit &hit);
    std::vector<MenuItem> link_items(size_t link);
    void start_link();
    void apply_link(const std::string &address);
    bool edit_markup(const Editor::Operation &operation); // keeps the selection if the visible text stays the same
    void draw_link_window(Canvas &canvas);

    // app_board.cpp
    bool showing_board() const { return board_model_ && !board_as_text_; }
    void layout_board();
    void layout_open_card();
    LayoutStyle card_style(bool in_window) const;
    float card_px(float logical) const { return logical * scale_ * settings().zoom; }
    Rect card_window() const;
    std::string card_path() const;
    static uint32_t card_id(CardPlace place) { return (uint32_t)(place.column << 16 | place.card); }
    static CardPlace card_place(uint32_t id) { return {id >> 16, id & 0xFFFF}; }
    void open_card(CardPlace place, bool in_window, std::optional<std::pair<float, float>> click = {});
    bool card_changed() const; // since it was last written to the board
    void store_card();
    void write_card(const std::string &text, const std::string &details);
    void close_card(bool keep);
    void forget_card();
    void sync_card(bool follow_caret);
    bool card_key(const Event &event);
    bool edit_board(const std::function<BoardEdit(std::string_view)> &edit);
    void finish_board_input();
    void reset_board();
    void toggle_board_text();
    void start_new_card(size_t column, bool on_top);
    void start_new_column();
    void drag_card(const Event &event);
    void drop_card();
    bool board_wheel(const Event &event, float amount);
    void create_board(const std::string &directory);

    // app_jobs.cpp: git and copying files
    void queue_job(Job job);
    void start_job();
    static bool reads_repository(Job::Kind kind) { return kind == Job::Kind::Status || kind == Job::Kind::Committed; }
    bool job_ended(); // true once, when the running job has ended
    void drop_push();
    bool push_waits() const { return !jobs_.empty() && jobs_.front().kind == Job::Kind::Push; }
    void finish_job();
    void finish_all_jobs();
    bool changing_files() const;
    std::string repository_directory() const; // empty outside of a repository
    void refresh_git();
    void refresh_committed();
    void watch_repository(std::vector<std::string> folders);
    void pull();
    void merge_fetched();
    void push();
    bool pulling() const;
    bool pushing() const;
    bool job_pending(std::initializer_list<Job::Kind> kinds) const; // running or waiting
    GitState git_state(const std::string &path) const;
    void start_commit(bool and_push); // of the current document
    void commit(const std::string &message);
    void revert();

    // app_changes.cpp: what differs from the last commit
    void set_committed(std::optional<std::string> text);
    void compare_with_commit();
    void place_change_marks();
    void show_change(size_t index);
    void layout_peek();
    void step_change(bool forward);
    void revert_change();

    // app_edit.cpp: keyboard editing and the caret
    bool edit_key(const Event &event); // true if the key was used
    void command(Command command);
    Editor &text() { return board_.open ? board_.editor : editor_; } // what the keyboard edits: the document, or the open card of a board
    Layout &text_layout() { return board_.open ? board_.layout : layout_; }
    void sync(bool follow_caret); // after anything that may have changed text()
    void sync_document(bool follow_caret);
    void document_changed();
    void place_caret(uint32_t offset, bool extend);
    void move_vertically(bool down, bool extend, float distance = 0);
    void move_by_paragraph(bool down, bool extend);
    void move_to_line_edge(bool end, bool extend);
    void paste();
    const Run *caret_run();
    std::optional<Rect> caret_rect(); // in the space of text_layout()

    // view.cpp: the document
    void draw_document(Canvas &canvas);
    struct TextView { // laid out text, somewhere in the window
        const Document &doc;
        const Layout &layout;
        float x = 0, y = 0;            // where the layout's origin goes
        float left = 0, width = 0;     // column in the layout; images are centered in it
        Rect visible;                  // clicks elsewhere do not count
        TextRange selected;
        bool searched = false;         // show the matches of the find bar
        bool editable = false;         // tasks can be ticked
        bool clickable = true;         // links
        bool board_links = false;      // the text is not in text(), so links need a list of their own
    };
    void draw_text(Canvas &canvas, const TextView &view);
    void draw_highlight(Canvas &canvas, const TextView &view, const Run &run, TextRange range, Color color);
    void draw_picture(Canvas &canvas, const ImageRef &image, const Rect &area);
    void draw_formula(Canvas &canvas, const Formula &formula, float size, float x, float baseline, Color color);
    void draw_run(Canvas &canvas, const TextView &view, const Run &run);
    void add_clipped_hit(Action action, uint32_t index, const Rect &area, const Rect &visible, std::string_view tip = {});
    void draw_caret(Canvas &canvas, float x, float y);
    void draw_scrollbar(Canvas &canvas);

    // view_changes.cpp
    void draw_change_marks(Canvas &canvas, const Rect &viewport, float y);
    void draw_scrollbar_marks(Canvas &canvas);
    Rect peek_area() const;
    void draw_peek(Canvas &canvas);

    // view_board.cpp
    void draw_board(Canvas &canvas);
    void draw_column(Canvas &canvas, size_t index, const Rect &space, const Rect &visible);
    void draw_card(Canvas &canvas, CardPlace place, const Rect &area, const Rect &visible);
    void draw_open_card(Canvas &canvas, float x, float y, float width, const Rect &visible);
    void draw_dragged_card(Canvas &canvas);
    void draw_card_window(Canvas &canvas);
    void draw_outlined(Canvas &canvas, const Rect &area, float radius, Color border, Color fill);
    float card_height(size_t column, size_t card) const;

    // view_widgets.cpp
    float label_width(std::string_view text, Face face, float size);
    float draw_label(Canvas &canvas, std::string_view text, float x, float baseline, float max_width, Face face, float size, Color color);
    void draw_label_in(Canvas &canvas, std::string_view text, const Rect &area, Face face, float size, Color color); // vertically centered
    float text_button(Canvas &canvas, std::string_view label, float x, float y, float height, const Hit &hit, bool active, Face face = Face::Sans, bool enabled = true);
    struct IconButton { Icon icon; Action action; std::string_view tip; uint32_t index = 0; bool active = false, enabled = true, danger = false; };
    void icon_button(Canvas &canvas, const Rect &rect, const IconButton &button);
    void draw_field(Canvas &canvas, Field which, const Rect &area, std::string_view hint);
    Color git_color(GitState state) const;
    void draw_popup(Canvas &canvas, const Rect &area, float radius); // background of menus, dialogs and the like
    void cover(Action when_clicked); // nothing drawn so far can be clicked any more
    bool hovered(const Rect &rect) const { return rect.contains(mouse_x_, mouse_y_); }

    // view_bars.cpp
    void draw_title_bar(Canvas &canvas);
    void draw_tabs(Canvas &canvas, float left, float right);
    void draw_tab(Canvas &canvas, size_t index, const Rect &area);
    void draw_header(Canvas &canvas);
    void draw_path(Canvas &canvas, const Rect &area);
    uint16_t text_style() const;
    void draw_toolbar(Canvas &canvas);
    void draw_find_bar(Canvas &canvas);

    // view_panels.cpp
    void draw_outline(Canvas &canvas);
    void draw_home(Canvas &canvas);
    float draw_cards(Canvas &canvas, std::string_view title, const std::vector<std::string> &paths, bool folders, const Rect &area, float y);

    // view_sidebar.cpp
    void draw_sidebar(Canvas &canvas);
    void draw_no_folder(Canvas &canvas, const Rect &area);
    void draw_sidebar_header(Canvas &canvas, const Rect &area);
    void draw_branch(Canvas &canvas, const Rect &area);
    float draw_tree(Canvas &canvas, const Rect &area);
    void draw_tree_row(Canvas &canvas, size_t index, const Rect &area, float indent);
    float draw_found(Canvas &canvas, const Rect &area);

    // view_overlays.cpp
    void draw_notice(Canvas &canvas);
    void draw_tooltip(Canvas &canvas);
    void draw_dialog(Canvas &canvas);
    void draw_settings(Canvas &canvas);
    void draw_picker(Canvas &canvas);
    void draw_menu(Canvas &canvas);
    void draw_menu_formats(Canvas &canvas, const Rect &row);
    void draw_commit(Canvas &canvas);

    static constexpr float kTitleBarHeight = 40, kHeaderHeight = 32, kToolbarHeight = 36, kPagePadding = 36, kResizeBorder = 6, kScrollbarWidth = 12;
    static constexpr float kOutlineWidth = 220, kOutlineGap = 20, kSidebarGap = 12, kMinWidthForOutline = 640, kOutlineRowHeight = 26, kUiTextSize = 13, kFieldMargin = 6; // kFieldMargin: beside the text of a field, where clicks count too
    static constexpr float kMinWidthForSidebar = 520, kPickerRowHeight = 28, kPickerListHeight = 308;
    static constexpr float kPeekSignWidth = 26, kPeekPadding = 8;

    static constexpr float kColumnWidth = 280, kColumnPadding = 8, kCardPadding = 10, kCardPaddingY = 8, kCardTextSize = 13, kCardWindowPadding = 20;

    Fonts &fonts_;
    Window *window_;
    SessionStore store_;
    TabList tabs_;
    Editor editor_;                // the document of the active tab
    std::string read_only_reason_; // empty while the document can be edited
    Layout layout_;
    std::optional<Board> board_model_; // if the document is a Kanban board
    BoardView board_;
    bool board_as_text_ = false;
    ImageCache images_;
    FileWatch watch_;
    std::vector<std::pair<std::string, std::string>> moves_; // seen by watch_, not yet applied
    FileTree tree_;                  // without a root while no folder is open
    FolderSearch search_;
    std::string searched_;           // the query `search_` is working on
    std::string new_file_directory_;
    Picker picker_;
    std::vector<MenuItem> menu_; // empty while no menu is open
    float menu_x_ = 0, menu_y_ = 0;
    bool menu_formats_ = false; // with a row of buttons for the style of the selection
    bool editing_link_ = false; // rather than adding one, while Field::Link is open
    struct Suggestions { size_t begin = 0; NoteList list; std::vector<std::string> shown; size_t selected = 0; }; // `begin`: of the link's target in the source
    std::optional<Suggestions> suggestions_; // only while a link is typed
    size_t dismissed_link_ = kNone;
    struct { std::string path; bool new_tab = false; } missing_note_; // what Dialog::CreateNote is about
    Process process_;
    PrintDialog print_dialog_;
    Job job_;                    // the one that is running
    std::vector<Job> jobs_;      // waiting
    GitStatus git_;
    GitBranch branch_;
    std::vector<std::string> repository_folders_; // below the open folder, with files that git knows
    std::vector<std::string> git_directories_;    // watched to notice what other programs do with git
    std::optional<std::string> committed_; // the document as it was committed last, if it was
    std::vector<LineChange> changes_;      // from there to what is in the editor
    std::vector<ChangeMark> change_marks_; // one for each, or none while they are not shown
    struct Peek { size_t change = 0; uint32_t removed = 0; Document doc; Layout layout; std::vector<TextRange> changed; float scroll = 0; }; // `removed`: how many lines of `doc` come from the commit, before the current ones
    std::optional<Peek> peek_; // the change that is shown in full
    std::vector<uint32_t> headings_; // block indices
    std::set<std::string> folded_;   // headings closed in the outline, by their text
    std::vector<Hit> hits_;

    int width_ = 0, height_ = 0;
    float scale_ = 1;
    bool dirty_ = true, quit_ = false;
    bool find_open_ = false, settings_open_ = false, search_open_ = false, tooltip_shown_ = false;
    bool commit_pushes_ = false; // what the open commit box does after committing

    float scroll_ = 0, scroll_target_ = 0, outline_scroll_ = 0, home_scroll_ = 0, sidebar_scroll_ = 0, picker_scroll_ = 0;
    float dragged_sidebar_width_ = 0; // logical pixels; 0: use the setting
    int64_t last_tick_ms_ = 0;
    std::array<int64_t, (size_t)Timer::Count> timers_{}; // when they fire; 0: not running

    float mouse_x_ = -1, mouse_y_ = -1;
    Drag drag_ = Drag::None;
    float drag_offset_ = 0;
    SelectUnit drag_unit_ = SelectUnit::Character;
    TextRange drag_origin_; // selected by the clicks before dragging; stays selected
    std::string pressed_link_; // opened on release, unless text was selected instead
    size_t drag_tab_ = 0;
    struct { uint32_t time_ms = 0, count = 0; float x = 0, y = 0; } last_click_;

    uint32_t laid_out_revision_ = 0;
    float goal_x_ = -1; // column that Up and Down try to keep
    std::string notice_;
    Dialog dialog_ = Dialog::None;
    std::vector<std::string> requested_; // files and folders to open, from the file manager or the command line
    std::function<void()> after_leave_;

    Field field_ = Field::None;
    std::array<TextField, (size_t)Field::Count> fields_;
    size_t renaming_tab_ = 0;
    std::vector<uint32_t> matches_; // text offsets
    size_t match_ = kNone;
};
