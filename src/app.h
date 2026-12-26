// Application state and input handling. Drawing lives in view.cpp.
#pragma once
#include "editor.h"
#include "font.h"
#include "images.h"
#include "layout.h"
#include "theme.h"
#include "wayland.h"

#include <optional>
#include <string>
#include <vector>

enum class Action : uint8_t { None, Outline, Find, Edit, Theme, Minimize, Maximize, Close, Heading, Link, Task, Command, FindField, ReplaceField, Replace, ReplaceAll, DialogButton };

enum class Command : uint8_t {
    Bold, Italic, Strike, Code, Heading1, Heading2, Heading3, Bullet, Numbered, Task, Quote, CodeBlock, Table, Rule,
    RowAbove, RowBelow, DeleteRow, ColumnLeft, ColumnRight, DeleteColumn, AlignLeft, AlignCenter, AlignRight, Count
};

struct Hit { Action action = Action::None; uint32_t index = 0; Rect rect; }; // clickable area of the last frame

class App {
public:
    App(Fonts &fonts, Window *window) : fonts_(fonts), window_(window) {} // window is null when rendering off-screen

    bool open(const std::string &path, std::string &error); // a missing file is started in edit mode
    void file_changed(); // the file on disk was written, possibly by us
    void resize(int width, int height, float scale);
    void handle(const Event &event);
    void tick(int64_t now_ms); // scroll animation, autosave, fading notices
    int wait_ms(int64_t now_ms) const; // until the next tick is needed; -1: no timer is running
    void draw(Canvas &canvas);

    void set_theme(size_t index) { theme_ = index % kThemes.size(); relayout(); }
    const std::string &path() const { return editor_.path(); }
    bool dirty() const { return dirty_; }
    bool animating() const { return scroll_ != scroll_target_; }
    bool should_quit() const { return quit_; }
    void request_redraw() { dirty_ = true; }

private:
    enum class Leave : uint8_t { None, Quit, StopEditing, Reload, OpenPath }; // what to do once changes are dealt with
    enum class Dialog : uint8_t { None, Unsaved, Conflict };
    enum class Field : uint8_t { None, Query, Replacement }; // which part of the find bar takes the keyboard
    static constexpr size_t kNone = SIZE_MAX;

    // app.cpp
    void relayout();
    void press(const Event &event);
    void key(const Event &event);
    void find_key(const Event &event);
    void open_find(Field field);

    // app_edit.cpp
    void start_editing();
    void request_leave(Leave leave, std::string path = {});
    void finish_leave();
    bool save(bool overwrite);
    void answer_dialog(size_t button);
    bool edit_key(const Event &event); // true if the key was used
    void command(Command command);
    void sync(bool follow_caret); // after anything that may have changed the document
    void place_caret(uint32_t offset, bool extend);
    void move_vertically(bool down, bool extend, float distance = 0);
    void move_to_line_edge(bool end, bool extend);
    void paste();
    void replace_match();
    void replace_all();
    void notify(std::string text);
    const Run *caret_run() const;
    std::optional<Rect> caret_rect(); // in document space
    void drag(const Event &event);
    void run(const Hit &hit);
    void follow_link(const std::string &href);
    void scroll_to(float y, bool animate);
    void update_matches();
    void show_match(size_t index);
    void hover(const Event &event);
    void copy_selection();
    void select_word(uint32_t offset);
    uint32_t resize_edge(float x, float y) const;
    const Hit *hit_at(float x, float y) const;
    bool editing() const { return editor_.editing(); }
    float content_top() const { return px(kTitleBarHeight + (editing() ? kToolbarHeight : 0)); }
    float viewport_height() const { return (float)height_ - content_top(); }
    float sidebar_width() const;
    float max_scroll() const;
    float to_document_y(float y) const;
    float block_y(size_t block) const { return layout_.blocks[block].y; }
    size_t current_heading() const;
    float px(float logical) const { return logical * scale_; }
    const Theme &theme() const { return kThemes[theme_]; }

    // view.cpp
    void draw_document(Canvas &canvas);
    void draw_highlight(Canvas &canvas, const Run &run, TextRange range, Role role, float origin);
    void draw_run(Canvas &canvas, const Run &run, float origin);
    void draw_scrollbar(Canvas &canvas);
    void draw_outline(Canvas &canvas);
    void draw_title_bar(Canvas &canvas);
    void draw_find_bar(Canvas &canvas);
    void draw_caret(Canvas &canvas, float origin);
    void draw_toolbar(Canvas &canvas);
    void draw_notice(Canvas &canvas);
    void draw_dialog(Canvas &canvas);
    float label_width(std::string_view text, Face face, float size);
    float text_button(Canvas &canvas, std::string_view label, float x, float y, float height, const Hit &hit, bool active, Face face = Face::Sans);
    float draw_label(Canvas &canvas, std::string_view text, float x, float baseline, float max_width, Face face, float size, Color color);
    void button(Canvas &canvas, const Rect &rect, Action action, bool active);

    static constexpr float kToolbarHeight = 36;
    static constexpr float kTitleBarHeight = 40, kSidebarWidth = 240, kMinWidthForSidebar = 700, kPagePadding = 36, kResizeBorder = 6, kScrollbarWidth = 12;

    Fonts &fonts_;
    Window *window_;
    Editor editor_;
    Layout layout_;
    ImageCache images_;
    std::vector<uint32_t> headings_; // block indices
    std::vector<Hit> hits_;

    int width_ = 0, height_ = 0;
    float scale_ = 1, zoom_ = 1;
    size_t theme_ = 0;
    bool outline_open_ = true, find_open_ = false, dirty_ = true, quit_ = false;

    float scroll_ = 0, scroll_target_ = 0, outline_scroll_ = 0;
    int64_t last_tick_ms_ = 0;

    float mouse_x_ = -1, mouse_y_ = -1;
    enum class Drag : uint8_t { None, Select, Scrollbar } drag_ = Drag::None;
    float drag_offset_ = 0;
    uint32_t last_click_ms_ = 0;

    uint32_t laid_out_revision_ = 0;
    float goal_x_ = -1; // column that Up and Down try to keep
    int64_t now_ms_ = 0, autosave_at_ms_ = 0, notice_until_ms_ = 0; // 0: not running
    std::string notice_;
    Dialog dialog_ = Dialog::None;
    Leave leave_ = Leave::None;
    std::string leave_path_;

    Field field_ = Field::None;
    std::string query_, replacement_;
    std::vector<uint32_t> matches_; // text offsets
    size_t match_ = kNone;
};
