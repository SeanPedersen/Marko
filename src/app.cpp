// Input, scrolling, selection, search and navigation.
#include "app.h"
#include "file_store.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

constexpr uint32_t kLeftButton = 0x110;
constexpr uint32_t kDoubleClickMs = 400;
constexpr float kWheelLines = 3, kWheelStep = 15; // compositors report 15 per wheel notch
constexpr float kScrollTimeConstantMs = 55;
constexpr float kMinZoom = 0.5f, kMaxZoom = 3.0f, kZoomStep = 1.1f;
constexpr float kMatchContext = 0.3f; // a found match is placed at this fraction of the viewport

// Detaches through an intermediate shell so no zombie is left behind.
void open_externally(const std::string &url) {
    pid_t pid = 0;
    const char *arguments[] = {"sh", "-c", "xdg-open \"$1\" >/dev/null 2>&1 &", "sh", url.c_str(), nullptr};
    if (posix_spawn(&pid, "/bin/sh", nullptr, nullptr, const_cast<char **>(arguments), environ) == 0) waitpid(pid, nullptr, 0);
}

bool is_word_char(char32_t cp) { return cp == '_' || (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp < 0x2000); }

} // namespace

bool App::open(const std::string &path, std::string &error) {
    if (file_exists(path) ? !editor_.open(path, error) : !editor_.begin_editing(path, error)) return false;
    images_.clear();
    scroll_ = scroll_target_ = outline_scroll_ = 0;
    drag_ = Drag::None;
    autosave_at_ms_ = 0;
    sync(false);
    if (window_) window_->set_title(fs::path(path).filename().string() + " - marko");
    return true;
}

void App::resize(int width, int height, float scale) {
    width_ = width;
    height_ = height;
    scale_ = scale;
    relayout();
}

float App::sidebar_width() const {
    return outline_open_ && !headings_.empty() && width_ >= px(kMinWidthForSidebar) ? px(kSidebarWidth) : 0;
}

float App::max_scroll() const { return std::max(0.0f, layout_.height + 2 * px(kPagePadding) - viewport_height()); }
float App::to_document_y(float y) const { return y - content_top() - px(kPagePadding) + scroll_; }

// Keeps the first visible block in place, whatever changed.
void App::relayout() {
    dirty_ = true;
    if (width_ <= 0) return;
    const size_t anchor = layout_.blocks.size() == editor_.doc.blocks.size() ? layout_.first_block_below(scroll_ - px(kPagePadding)) : kNone;
    const bool anchored = anchor < layout_.blocks.size() && scroll_ > 0;
    const float within = anchored ? scroll_ - block_y(anchor) : 0;

    const float unit = scale_ * zoom_, left = sidebar_width(), available = (float)width_ - left - 2 * px(kPagePadding);
    const float column = std::max(std::min(available, theme().column_width * unit), px(80));
    const float size = theme().text_size * unit;
    layout_ = {}; // release before building the replacement
    layout_ = layout_document(editor_.doc, fonts_, {.x = std::round(left + ((float)width_ - left - column) / 2), .width = std::floor(column), .text_size = size, .line_height = std::round(size * theme().line_height), .unit = unit});
    scroll_to(anchored ? block_y(anchor) + within : scroll_, false);
}

void App::scroll_to(float y, bool animate) {
    scroll_target_ = std::round(std::clamp(y, 0.0f, max_scroll()));
    if (!animate) scroll_ = scroll_target_;
    dirty_ = true;
}

void App::tick(int64_t now_ms) {
    const float elapsed = std::clamp((float)(now_ms - last_tick_ms_), 1.0f, 50.0f);
    last_tick_ms_ = now_ms_ = now_ms;
    if (notice_until_ms_ && now_ms >= notice_until_ms_) { notice_until_ms_ = 0; dirty_ = true; }
    if (autosave_at_ms_ && now_ms >= autosave_at_ms_ && dialog_ == Dialog::None) save(false);
    if (!animating()) return;
    scroll_ += (scroll_target_ - scroll_) * (1 - std::exp(-elapsed / kScrollTimeConstantMs));
    if (std::abs(scroll_target_ - scroll_) < 0.5f) scroll_ = scroll_target_;
    dirty_ = true;
}

size_t App::current_heading() const {
    const float line = scroll_ + viewport_height() * 0.15f;
    const auto after = std::ranges::partition_point(headings_, [&](uint32_t block) { return block_y(block) <= line; });
    return after == headings_.begin() ? 0 : (size_t)(after - headings_.begin()) - 1;
}

// ---- Pointer ----

const Hit *App::hit_at(float x, float y) const {
    for (auto hit = hits_.rbegin(); hit != hits_.rend(); ++hit) if (hit->rect.contains(x, y)) return &*hit; // topmost first
    return nullptr;
}

uint32_t App::resize_edge(float x, float y) const {
    if (!window_ || window_->maximized()) return kEdgeNone;
    const float border = px(kResizeBorder);
    return (y < border ? kEdgeTop : y >= height_ - border ? kEdgeBottom : 0u) | (x < border ? kEdgeLeft : x >= width_ - border ? kEdgeRight : 0u);
}

void App::hover(const Event &e) {
    const Hit *before = hit_at(mouse_x_, mouse_y_);
    const Hit *now = hit_at(e.x, e.y);
    mouse_x_ = e.x;
    mouse_y_ = e.y;
    if (before != now) dirty_ = true;
    if (!window_) return;
    constexpr std::pair<uint32_t, Cursor> kEdgeCursors[] = {
        {kEdgeTop, Cursor::ResizeN}, {kEdgeBottom, Cursor::ResizeS}, {kEdgeLeft, Cursor::ResizeW}, {kEdgeRight, Cursor::ResizeE}, {kEdgeTop | kEdgeLeft, Cursor::ResizeNW},
        {kEdgeTop | kEdgeRight, Cursor::ResizeNE}, {kEdgeBottom | kEdgeLeft, Cursor::ResizeSW}, {kEdgeBottom | kEdgeRight, Cursor::ResizeSE}};
    const uint32_t edge = resize_edge(e.x, e.y);
    for (const auto &[mask, cursor] : kEdgeCursors) if (mask == edge) return window_->set_cursor(cursor);
    const bool over_text = e.y > content_top() && e.x > sidebar_width() && e.x < width_ - px(kScrollbarWidth);
    const bool clickable = now && !(now->action == Action::Link && editing() && !e.mods.ctrl);
    window_->set_cursor(clickable ? Cursor::Pointer : over_text ? Cursor::Text : Cursor::Default);
}

void App::handle(const Event &e) {
    using Kind = Event::Kind;
    switch (e.kind) {
        case Kind::Resize: if (window_) resize(window_->width(), window_->height(), window_->scale()); return;
        case Kind::Close: return request_leave(Leave::Quit);
        case Kind::FocusLost: if (editor_.dirty() && dialog_ == Dialog::None) save(false); return;
        case Kind::Key: return key(e);
        case Kind::PointerMove: hover(e); if (drag_ != Drag::None) drag(e); return;
        case Kind::PointerLeave: mouse_x_ = mouse_y_ = -1; dirty_ = true; return;
        case Kind::PointerDown: if (e.button == kLeftButton) press(e); return;
        case Kind::PointerUp: drag_ = Drag::None; dirty_ = true; return;
        case Kind::Scroll: {
            const float line = theme().text_size * theme().line_height;
            const float amount = px(e.smooth_device ? e.delta : e.delta / kWheelStep * kWheelLines * line);
            if (e.x < sidebar_width()) { outline_scroll_ = std::max(0.0f, outline_scroll_ + amount); dirty_ = true; return; }
            return scroll_to(scroll_target_ + amount, !e.smooth_device);
        }
    }
}

void App::press(const Event &e) {
    const bool double_click = e.time_ms - last_click_ms_ < kDoubleClickMs;
    last_click_ms_ = double_click ? 0 : e.time_ms;
    if (const uint32_t edge = resize_edge(e.x, e.y)) return window_->start_resize(edge);
    const Hit *hit = hit_at(e.x, e.y);
    if (dialog_ != Dialog::None) { if (hit && hit->action == Action::DialogButton) run(Hit(*hit)); return; }
    if (hit && !(hit->action == Action::Link && editing() && !e.mods.ctrl)) return run(Hit(*hit)); // while editing, links need Ctrl
    if (e.y < content_top() && e.y >= px(kTitleBarHeight)) return;
    if (e.y < content_top()) {
        if (!window_) return;
        return double_click ? window_->toggle_maximized() : window_->start_move();
    }
    if (e.x < sidebar_width()) return;
    if (e.x >= width_ - px(kScrollbarWidth) && max_scroll() > 0) {
        const float thumb = viewport_height() * viewport_height() / (viewport_height() + max_scroll());
        const float top = content_top() + scroll_ / max_scroll() * (viewport_height() - thumb);
        drag_ = Drag::Scrollbar;
        drag_offset_ = e.y >= top && e.y < top + thumb ? e.y - top : thumb / 2;
        return drag(e);
    }
    field_ = Field::None;
    goal_x_ = -1;
    if (editing() && !e.mods.shift && to_document_y(e.y) > layout_.height) { editor_.set_caret_at_end(); return sync(true); }
    const uint32_t offset = offset_at(editor_.doc, layout_, fonts_, e.x, to_document_y(e.y));
    drag_ = Drag::Select;
    dirty_ = true;
    if (double_click) { drag_ = Drag::None; return select_word(offset); }
    place_caret(offset, e.mods.shift);
}

void App::drag(const Event &e) {
    dirty_ = true;
    if (drag_ == Drag::Scrollbar) {
        const float thumb = viewport_height() * viewport_height() / (viewport_height() + max_scroll());
        return scroll_to((e.y - drag_offset_ - content_top()) / std::max(1.0f, viewport_height() - thumb) * max_scroll(), false);
    }
    place_caret(offset_at(editor_.doc, layout_, fonts_, e.x, to_document_y(e.y)), true);
    if (e.y > height_) scroll_to(scroll_ + (e.y - height_), false);
    if (e.y < content_top()) scroll_to(scroll_ + (e.y - content_top()), false);
}

void App::select_word(uint32_t offset) {
    uint32_t begin = offset, end = offset;
    const std::string_view text = editor_.doc.text;
    while (begin > 0 && is_word_char(decode_utf8(text, previous_char(text, begin)).cp)) begin = (uint32_t)previous_char(text, begin);
    while (end < text.size() && is_word_char(decode_utf8(text, end).cp)) end += decode_utf8(text, end).length;
    place_caret(begin, false);
    place_caret(end, true);
}

void App::run(const Hit &hit) {
    dirty_ = true;
    switch (hit.action) {
        case Action::Outline: outline_open_ = !outline_open_; return relayout();
        case Action::Find:
            if (find_open_) { find_open_ = false; field_ = Field::None; return update_matches(); }
            return open_find(Field::Query);
        case Action::Edit: return editing() ? request_leave(Leave::StopEditing) : start_editing();
        case Action::Task: editor_.edit([&](const EditContext &c) { return toggle_task(c, hit.index); }); return sync(false);
        case Action::Command: return command((Command)hit.index);
        case Action::FindField: field_ = Field::Query; return;
        case Action::ReplaceField: field_ = Field::Replacement; return;
        case Action::Replace: return replace_match();
        case Action::ReplaceAll: return replace_all();
        case Action::DialogButton: return answer_dialog(hit.index);
        case Action::Theme: return set_theme(theme_ + 1);
        case Action::Minimize: if (window_) window_->minimize(); return;
        case Action::Maximize: if (window_) window_->toggle_maximized(); return;
        case Action::Close: return request_leave(Leave::Quit);
        case Action::Heading: return scroll_to(block_y(hit.index), true);
        case Action::Link: return follow_link(std::string(editor_.doc.links[hit.index]));
        case Action::None: return;
    }
}

// Web links go to the browser and text documents open here. Other local files are ignored, so a document cannot launch programs.
void App::follow_link(const std::string &href) {
    if (href.starts_with("http://") || href.starts_with("https://") || href.starts_with("mailto:")) return open_externally(href);
    const size_t hash = href.find('#');
    const std::string file = href.substr(0, hash), anchor = hash == href.npos ? "" : href.substr(hash + 1);
    if (!file.empty()) {
        const fs::path target = fs::path(editor_.path()).parent_path() / file;
        const std::string extension = target.extension().string();
        const bool readable = std::ranges::contains(std::initializer_list<std::string_view>{".md", ".markdown", ".txt", ".yaml", ".yml"}, std::string_view(extension));
        std::string error;
        if (!readable || !file_exists(target.string())) return;
        if (editor_.dirty()) return request_leave(Leave::OpenPath, target.string());
        if (!open(target.string(), error)) return notify(error);
    }
    for (const uint32_t block : headings_) if (!anchor.empty() && anchor_slug(editor_.doc.block_text(editor_.doc.blocks[block])) == anchor) return scroll_to(block_y(block), true);
}

// ---- Keyboard ----

void App::key(const Event &e) {
    if (dialog_ != Dialog::None) { if (e.key == kKeyReturn) answer_dialog(0); if (e.key == kKeyEscape) answer_dialog(2); return; }
    if (edit_key(e)) return;
    const float page = viewport_height() * 0.9f, line = px(theme().text_size * theme().line_height);
    if (e.mods.ctrl) {
        switch (e.key | 0x20) { // letters regardless of Shift
            case 'e': return run({.action = Action::Edit});
            case 'f': return open_find(Field::Query);
            case 'h': return editing() ? open_find(Field::Replacement) : (void)0;
            case 'b': return run({.action = Action::Outline});
            case 't': return run({.action = Action::Theme});
            case 'r': return request_leave(Leave::Reload);
            case 'a': place_caret(0, false); return place_caret((uint32_t)editor_.doc.text.size(), true);
            case 'c': return copy_selection();
            case 'q':
            case 'w': return request_leave(Leave::Quit);
            default: break;
        }
        if (e.key == '0') zoom_ = 1;
        else if (e.key == '+' || e.key == '=') zoom_ = std::min(zoom_ * kZoomStep, kMaxZoom);
        else if (e.key == '-') zoom_ = std::max(zoom_ / kZoomStep, kMinZoom);
        else return;
        return relayout();
    }
    if (e.key == kKeyF3) return show_match(e.mods.shift ? match_ - 1 : match_ + 1);
    if (field_ != Field::None && (e.key < kKeyEscape || e.key == kKeyEscape || e.key == kKeyReturn || e.key == kKeyBackspace || e.key == kKeyTab)) return find_key(e);
    switch (e.key) {
        case kKeyEscape: if (find_open_) return run({.action = Action::Find}); editor_.anchor = editor_.focus; dirty_ = true; return;
        case kKeyHome: return scroll_to(0, true);
        case kKeyEnd: return scroll_to(max_scroll(), true);
        case kKeyPageUp: return scroll_to(scroll_target_ - page, true);
        case kKeyPageDown: return scroll_to(scroll_target_ + page, true);
        case ' ': return scroll_to(scroll_target_ + (e.mods.shift ? -page : page), true);
        case kKeyUp:
        case 'k': return scroll_to(scroll_target_ - 2 * line, true);
        case kKeyDown:
        case 'j': return scroll_to(scroll_target_ + 2 * line, true);
        default: return;
    }
}

void App::open_find(Field field) {
    find_open_ = true;
    field_ = field;
    const std::string selected(editor_.doc.slice(editor_.selection().begin, editor_.selection().end));
    if (!selected.empty() && !selected.contains('\n')) query_ = selected;
    if (query_.empty()) field_ = Field::Query;
    update_matches();
    dirty_ = true;
}

void App::find_key(const Event &e) {
    dirty_ = true;
    if (e.key == kKeyEscape) return run({.action = Action::Find});
    if (e.key == kKeyTab) { if (editing()) field_ = field_ == Field::Query ? Field::Replacement : Field::Query; return; }
    if (e.key == kKeyReturn && field_ == Field::Replacement) return replace_match();
    if (e.key == kKeyReturn) return show_match(e.mods.shift ? match_ - 1 : match_ + 1);
    std::string &text = field_ == Field::Query ? query_ : replacement_;
    if (e.key == kKeyBackspace) text.resize(previous_char(text, text.size()));
    else append_utf8(text, e.key);
    if (field_ == Field::Replacement) return;
    update_matches();
    const float top = scroll_;
    for (size_t i = 0; i < matches_.size(); i++) { // continue from the visible position
        const auto run = std::ranges::partition_point(layout_.runs, [&](const Run &r) { return r.end <= matches_[i]; });
        if (run != layout_.runs.end() && run->top >= top) return show_match(i);
    }
    show_match(0);
}

void App::update_matches() {
    matches_.clear();
    match_ = kNone;
    if (!find_open_ || query_.empty()) return;
    const std::string_view text = editor_.doc.text;
    for (uint32_t at = 0; at + query_.size() <= text.size();) {
        if (equal_ignoring_ascii_case(text.substr(at, query_.size()), query_)) { matches_.push_back(at); at += (uint32_t)query_.size(); }
        else at++;
    }
}

void App::show_match(size_t index) {
    if (matches_.empty()) return;
    match_ = index == kNone || index == kNone - 1 ? matches_.size() - 1 : index % matches_.size();
    const auto run = std::ranges::partition_point(layout_.runs, [&](const Run &r) { return r.end <= matches_[match_]; });
    dirty_ = true;
    if (run == layout_.runs.end()) return;
    const float top = run->top + px(kPagePadding);
    const bool visible = top >= scroll_target_ + px(kTitleBarHeight) && top + run->height <= scroll_target_ + viewport_height();
    if (!visible) scroll_to(top - viewport_height() * kMatchContext, true);
}

void App::copy_selection() {
    const TextRange r = editor_.selection();
    if (window_ && !r.empty()) window_->copy_text(std::string(editor_.doc.slice(r.begin, r.end)));
}
