// Edit mode: keyboard editing, caret movement, saving, and the prompts that protect unsaved changes.
#include "app.h"
#include "file_store.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace {

constexpr int64_t kAutosaveDelayMs = 1500, kNoticeMs = 2500;

} // namespace

// ---- Entering, leaving and saving ----

void App::start_editing() {
    std::string error;
    const float position = scroll_;
    const std::string path = editor_.path();
    const uint32_t before = editor_.focus;
    if (!editor_.begin_editing(path, error)) return notify(error);
    sync(false);
    scroll_to(position, false);
    // Start where the reader clicked or, failing that, at the top of the visible page.
    const float top = scroll_ - px(kPagePadding);
    place_caret(before ? before : offset_at(editor_.doc, layout_, fonts_, 0, std::max(0.0f, top + px(theme().text_size))), false);
}

void App::request_leave(Leave leave, std::string path) {
    leave_ = leave;
    leave_path_ = std::move(path);
    dirty_ = true;
    if (editor_.dirty()) dialog_ = Dialog::Unsaved;
    else finish_leave();
}

void App::finish_leave() {
    const Leave leave = std::exchange(leave_, Leave::None);
    const std::string path = leave == Leave::OpenPath ? leave_path_ : editor_.path();
    const float position = scroll_;
    std::string error;
    autosave_at_ms_ = 0;
    dialog_ = Dialog::None;
    dirty_ = true;
    switch (leave) {
        case Leave::None: return;
        case Leave::Quit: quit_ = true; return;
        case Leave::OpenPath: if (!open(path, error)) notify(error); return;
        case Leave::StopEditing: editor_.stop_editing(); sync(false); return scroll_to(position, false);
        case Leave::Reload: {
            const bool was_editing = editing();
            if (!file_exists(path)) return;
            if (was_editing ? !editor_.begin_editing(path, error) : !editor_.open(path, error)) return notify(error);
            images_.clear();
            sync(false);
            return scroll_to(position, false);
        }
    }
}

bool App::save(bool overwrite) {
    std::string error;
    autosave_at_ms_ = 0;
    dirty_ = true;
    if (!editor_.dirty() && file_exists(editor_.path())) return true;
    switch (editor_.save(overwrite, error)) {
        case Editor::SaveResult::Saved: return true;
        case Editor::SaveResult::ChangedOnDisk: dialog_ = Dialog::Conflict; return false;
        case Editor::SaveResult::Failed: notify(error); return false; // tried again after the next edit
    }
    return false;
}

void App::file_changed() {
    if (!editing()) {
        leave_ = Leave::Reload;
        return finish_leave();
    }
    if (!editor_.changed_on_disk()) return; // our own save
    if (editor_.dirty()) { dialog_ = Dialog::Conflict; dirty_ = true; return; }
    leave_ = Leave::Reload;
    finish_leave();
}

// Buttons: 0 keeps the edits, 1 drops them, 2 decides later.
void App::answer_dialog(size_t button) {
    const Dialog dialog = std::exchange(dialog_, Dialog::None);
    dirty_ = true;
    if (button == 2) { leave_ = Leave::None; return; }
    if (button == 0) { if (save(dialog == Dialog::Conflict)) finish_leave(); return; }
    if (dialog == Dialog::Conflict && leave_ == Leave::None) leave_ = Leave::Reload;
    finish_leave();
}

void App::notify(std::string text) {
    notice_ = std::move(text);
    notice_until_ms_ = now_ms_ + kNoticeMs;
    dirty_ = true;
}

int App::wait_ms(int64_t now) const {
    int64_t next = INT64_MAX;
    if (notice_until_ms_) next = notice_until_ms_;
    if (autosave_at_ms_ && dialog_ == Dialog::None) next = std::min(next, autosave_at_ms_);
    return next == INT64_MAX ? -1 : (int)std::max<int64_t>(0, next - now);
}

// ---- Caret ----

void App::sync(bool follow_caret) {
    dirty_ = true;
    if (laid_out_revision_ != editor_.revision) {
        laid_out_revision_ = editor_.revision;
        headings_.clear();
        for (uint32_t i = 0; i < editor_.doc.blocks.size(); i++) if (editor_.doc.blocks[i].kind == BlockKind::Heading) headings_.push_back(i);
        relayout();
        const size_t match = match_;
        update_matches();
        if (match < matches_.size()) match_ = match;
        autosave_at_ms_ = editor_.dirty() ? now_ms_ + kAutosaveDelayMs : 0;
    }
    if (!follow_caret) return;
    const auto caret = caret_rect();
    if (!caret) return;
    const float top = caret->y + px(kPagePadding), margin = px(theme().text_size);
    if (top - margin < scroll_target_) scroll_to(top - margin, false);
    else if (top + caret->h + margin > scroll_target_ + viewport_height()) scroll_to(top + caret->h + margin - viewport_height(), false);
}

void App::place_caret(uint32_t offset, bool extend) {
    editor_.set_caret(offset, extend);
    sync(editing() && drag_ == Drag::None);
}

const Run *App::caret_run() const {
    const auto next = std::ranges::partition_point(layout_.runs, [&](const Run &r) { return r.begin <= editor_.focus; });
    if (next == layout_.runs.begin()) return nullptr;
    const Run &run = *(next - 1);
    return !run.marker && run.end >= editor_.focus ? &run : nullptr;
}

std::optional<Rect> App::caret_rect() {
    const Run *run = caret_run();
    if (!run) return {};
    const float height = std::min(run->height, run->size * 1.35f), width = std::max(1.0f, std::round(px(1.6f)));
    return Rect{std::round(text_x(editor_.doc, fonts_, *run, editor_.focus)), run->top + (run->height - height) / 2, width, height};
}

void App::move_vertically(bool down, bool extend, float distance) {
    const Run *run = caret_run();
    const auto caret = caret_rect();
    if (!run || !caret) return;
    if (goal_x_ < 0) goal_x_ = caret->x;
    // The closest line that lies entirely above or below the current one, by at least `distance`.
    const float edge = down ? run->top + run->height + distance - 1 : run->top - distance + 1;
    const Run *target = nullptr;
    for (const Run &r : layout_.runs) {
        if (r.marker || (down ? r.top < edge : r.top + r.height > edge)) continue;
        if (!target || (down ? r.top < target->top : r.top > target->top)) target = &r;
    }
    const float goal = goal_x_;
    if (target) place_caret(offset_at(editor_.doc, layout_, fonts_, goal, target->top + target->height / 2), extend);
    else if (down && !extend && distance == 0 && run->end == layout_.runs.back().end) { editor_.set_caret_at_end(); sync(true); }
    else place_caret(down ? (uint32_t)editor_.doc.text.size() : 0, extend);
    goal_x_ = goal;
}

void App::move_to_line_edge(bool end, bool extend) {
    const Run *run = caret_run();
    if (!run) return;
    const Run *const first = layout_.runs.data(), *const last = first + layout_.runs.size() - 1;
    if (end) while (run < last && run[1].top == run->top && run[1].begin == run->end) run++;
    else while (run > first && run[-1].top == run->top && run[-1].end == run->begin && !run[-1].marker) run--;
    const bool wrapped = end && run < last && run[1].begin == run->end && run->end > run->begin;
    place_caret(end ? wrapped ? (uint32_t)previous_char(editor_.doc.text, run->end) : run->end : run->begin, extend);
}

// ---- Keyboard ----

bool App::edit_key(const Event &e) {
    if (!editing()) return false;
    const bool shift = e.mods.shift, ctrl = e.mods.ctrl;
    const auto edited = [&](bool) { goal_x_ = -1; sync(true); return true; };
    if (ctrl) {
        switch (e.key < kKeyEscape ? e.key | 0x20 : 0) {
            case 's': if (save(false) && dialog_ == Dialog::None) notify("Saved"); return true;
            case 'z': return edited(shift ? editor_.redo() : editor_.undo());
            case 'y': return edited(editor_.redo());
            case 'v': paste(); return true;
            case 'x': if (shift) { command(Command::Strike); return true; } copy_selection(); return edited(!editor_.selection().empty() && editor_.edit(erase_backward));
            case 'b': if (!shift) return false; command(Command::Bold); return true;
            case 'i': if (!shift) return false; command(Command::Italic); return true;
            case 'k': if (!shift) return false; command(Command::Code); return true;
            default: break;
        }
    }
    if (field_ != Field::None) return false;
    if (e.mods.alt && cell_at(editor_.doc, editor_.focus)) { // table shortcuts
        if (e.key == kKeyDown) { command(shift ? Command::RowAbove : Command::RowBelow); return true; }
        if (e.key == kKeyUp) { command(shift ? Command::DeleteRow : Command::RowAbove); return true; }
        if (e.key == kKeyRight) { command(shift ? Command::DeleteColumn : Command::ColumnRight); return true; }
        if (e.key == kKeyLeft) { command(shift ? Command::DeleteColumn : Command::ColumnLeft); return true; }
    }
    const float page = viewport_height() * 0.85f;
    switch (e.key) {
        case kKeyLeft:
        case kKeyRight: {
            const bool forward = e.key == kKeyRight;
            const TextRange selected = editor_.selection();
            goal_x_ = -1;
            if (!selected.empty() && !shift && !ctrl) place_caret(forward ? selected.end : selected.begin, false);
            else place_caret(ctrl ? editor_.next_word(editor_.focus, forward) : editor_.next_stop(editor_.focus, forward), shift);
            return true;
        }
        case kKeyUp:
        case kKeyDown: move_vertically(e.key == kKeyDown, shift); return true;
        case kKeyPageUp:
        case kKeyPageDown: move_vertically(e.key == kKeyPageDown, shift, page); return true;
        case kKeyHome:
        case kKeyEnd:
            goal_x_ = -1;
            if (ctrl) place_caret(e.key == kKeyEnd ? (uint32_t)editor_.doc.text.size() : 0, shift);
            else move_to_line_edge(e.key == kKeyEnd, shift);
            return true;
        case kKeyReturn: return edited(shift ? editor_.edit(insert_line_break) : editor_.enter());
        case kKeyBackspace:
        case kKeyDelete: {
            const bool forward = e.key == kKeyDelete;
            if (ctrl && editor_.selection().empty()) editor_.set_caret(editor_.next_word(editor_.focus, forward), true);
            return edited(editor_.edit(forward ? erase_forward : erase_backward));
        }
        case kKeyTab: {
            if (const auto cell = cell_at(editor_.doc, editor_.focus)) {
                const Block &table = editor_.doc.blocks[block_at(editor_.doc, editor_.focus)];
                if (!shift && *cell + 1 == table.last) { command(Command::RowBelow); return true; }
                if (shift && *cell == table.first) return true;
                const Cell &next = editor_.doc.cells[shift ? *cell - 1 : *cell + 1];
                goal_x_ = -1;
                place_caret(editor_.doc.spans[next.first_span].begin, false);
                return true;
            }
            if (editor_.edit([&](const EditContext &c) { return indent_item(c, shift); })) return edited(true);
            const bool code = !editor_.doc.blocks.empty() && editor_.doc.blocks[block_at(editor_.doc, editor_.focus)].kind == BlockKind::Code;
            if (!shift && (code || editor_.doc.plain)) editor_.type(code ? "    " : "  ");
            return edited(true);
        }
        case kKeyEscape:
            if (find_open_) return false;
            if (!editor_.selection().empty()) place_caret(editor_.focus, false);
            else request_leave(Leave::StopEditing);
            return true;
        default: break;
    }
    if (ctrl || e.mods.alt || e.mods.super || e.key >= kKeyEscape || e.key < ' ') return false;
    std::string text;
    append_utf8(text, e.key);
    return edited(editor_.type(text));
}

void App::command(Command command) {
    constexpr Style kStyles[] = {kBold, kItalic, kStrike, kCode};
    const auto index = (size_t)command;
    goal_x_ = -1;
    field_ = Field::None;
    if (command == Command::Table) editor_.edit(insert_table);
    else if (command == Command::Rule) editor_.edit(insert_rule);
    else if (command <= Command::Code) {
        const uint32_t anchor = editor_.anchor, focus = editor_.focus; // styling does not change the visible text
        if (editor_.edit([&](const EditContext &c) { return toggle_style(c, kStyles[index]); })) {
            editor_.set_caret(anchor, false);
            if (focus != anchor) editor_.set_caret(focus, true);
        }
    } else if (command <= Command::CodeBlock) editor_.edit([&](const EditContext &c) { return toggle_block_style(c, (BlockStyle)(index - (size_t)Command::Heading1)); });
    else editor_.edit([&](const EditContext &c) { return edit_table(c, (TableEdit)(index - (size_t)Command::RowAbove)); });
    sync(true);
}

void App::paste() {
    if (!window_) return;
    TextFormat format;
    const std::string text = decode_text(window_->clipboard_text(), format); // normalizes line ends
    if (text.empty()) return;
    dirty_ = true;
    if (field_ != Field::None) {
        (field_ == Field::Query ? query_ : replacement_) += text.substr(0, text.find('\n'));
        return update_matches();
    }
    goal_x_ = -1;
    editor_.edit([&](const EditContext &c) { return insert_text(c, text); });
    sync(true);
}

// ---- Replace ----

void App::replace_match() {
    if (matches_.empty()) return;
    const size_t index = match_ < matches_.size() ? match_ : 0;
    editor_.replace_ranges({{matches_[index], matches_[index] + (uint32_t)query_.size()}}, replacement_);
    sync(false);
    if (!matches_.empty()) show_match(std::min(index, matches_.size() - 1));
}

void App::replace_all() {
    std::vector<TextRange> ranges;
    for (const uint32_t at : matches_) ranges.push_back({at, at + (uint32_t)query_.size()});
    const size_t count = ranges.size();
    if (!editor_.replace_ranges(ranges, replacement_)) return;
    sync(false);
    notify("Replaced " + std::to_string(count));
}
