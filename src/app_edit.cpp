// Keyboard editing and the caret.
#include "app.h"
#include "row_style.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {

constexpr int64_t kAutosaveDelayMs = 1500;

} // namespace

// ---- Caret ----

void App::sync(bool follow_caret) {
    if (drag_ == Drag::None && !(showing_board() && !board_.open)) text().update_open_formula(); // not while selecting, as it moves the text
    if (board_.open) sync_card(follow_caret);
    else sync_document(follow_caret);
    update_suggestions();
}

void App::sync_document(bool follow_caret) {
    dirty_ = true;
    if (laid_out_revision_ != editor_.revision) {
        document_changed();
        if (editor_.dirty()) arm(Timer::Autosave, kAutosaveDelayMs);
        else disarm(Timer::Autosave);
    }
    if (!follow_caret || showing_board()) return;
    const auto caret = caret_rect();
    if (!caret) return;
    const float top = caret->y + px(kPagePadding), margin = px(kTextSize);
    if (top - margin < scroll_target_) scroll_to(top - margin, false);
    else if (top + caret->h + margin > scroll_target_ + viewport_height()) scroll_to(top + caret->h + margin - viewport_height(), false);
}

void App::document_changed() {
    laid_out_revision_ = editor_.revision;
    if (field_ == Field::Link && !board_.open) field_ = Field::None; // its text may be gone
    board_model_ = editing() && !editor_.doc.plain ? parse_board(editor_.source()) : std::nullopt;
    if (!board_model_) forget_card();
    headings_.clear();
    if (!showing_board()) for (uint32_t i = 0; i < editor_.doc.blocks.size(); i++) if (editor_.doc.blocks[i].kind == BlockKind::Heading) headings_.push_back(i);
    compare_with_commit();
    relayout();
    const size_t match = match_;
    update_matches();
    if (match < matches_.size()) match_ = match;
}

void App::place_caret(uint32_t offset, bool extend) {
    text().set_caret(offset, extend);
    sync(editing() && drag_ == Drag::None);
}

const Run *App::caret_run() {
    const auto next = std::ranges::partition_point(text_layout().runs, [&](const Run &r) { return r.begin <= text().focus; });
    if (next == text_layout().runs.begin()) return nullptr;
    const Run &run = *(next - 1);
    return !run.marker && run.end >= text().focus ? &run : nullptr;
}

std::optional<Rect> App::caret_rect() {
    const Run *run = caret_run();
    if (!run) return {};
    const float height = std::min(run->height, run->size * 1.35f), width = std::max(1.0f, std::round(px(1.6f)));
    return Rect{std::round(text_x(text().doc, fonts_, *run, text().focus)), run->top + (run->height - height) / 2, width, height};
}

void App::move_vertically(bool down, bool extend, float distance) {
    const Run *run = caret_run();
    const auto caret = caret_rect();
    if (!run || !caret) return;
    if (goal_x_ < 0) goal_x_ = caret->x;
    // The closest line that lies entirely above or below the current one, by at least `distance`.
    const float edge = down ? run->top + run->height + distance - 1 : run->top - distance + 1;
    const Run *target = nullptr;
    for (const Run &r : text_layout().runs) {
        if (r.marker || (down ? r.top < edge : r.top + r.height > edge)) continue;
        if (!target || (down ? r.top < target->top : r.top > target->top)) target = &r;
    }
    const float goal = goal_x_;
    if (target) place_caret(offset_at(text().doc, text_layout(), fonts_, goal, target->top + target->height / 2), extend);
    else if (down && !extend && distance == 0 && run->end == text_layout().runs.back().end) { text().set_caret_at_end(); sync(true); }
    else place_caret(down ? (uint32_t)text().doc.text.size() : 0, extend);
    goal_x_ = goal;
}

// To the start of the paragraph or the end of it, and from there to that of the next one.
void App::move_by_paragraph(bool down, bool extend) {
    const auto edge = [&](uint32_t at) { const TextRange line = line_at(text().doc, at); return down ? line.end : line.begin; };
    const uint32_t from = text().focus, here = edge(from);
    goal_x_ = -1;
    place_caret(here == from ? edge(text().next_stop(from, down)) : here, extend);
}

void App::move_to_line_edge(bool end, bool extend) {
    const Run *run = caret_run();
    if (!run) return;
    const Run *const first = text_layout().runs.data(), *const last = first + text_layout().runs.size() - 1;
    if (end) while (run < last && run[1].top == run->top && run[1].begin == run->end) run++;
    else while (run > first && run[-1].top == run->top && run[-1].end == run->begin && !run[-1].marker) run--;
    const bool wrapped = end && run < last && run[1].begin == run->end && run->end > run->begin;
    place_caret(end ? wrapped ? (uint32_t)previous_char(text().doc.text, run->end) : run->end : run->begin, extend);
}

// ---- Keyboard ----

bool App::edit_key(const Event &e) {
    if (!editing()) return false;
    const bool shift = e.mods.shift, ctrl = e.mods.ctrl;
    if (showing_board() && !board_.open) { // no caret, but these still make sense
        const char32_t letter = ctrl && e.key < kKeyEscape ? e.key | 0x20 : 0;
        if (letter != 's' && letter != 'z' && letter != 'y') return true;
    }
    const auto edited = [&](bool) { goal_x_ = -1; sync(true); return true; };
    if (ctrl) {
        switch (e.key < kKeyEscape ? e.key | 0x20 : 0) {
            case 's': if (save(false, true) && dialog_ == Dialog::None) notify("Saved"); return true;
            case 'z': return edited(shift ? text().redo() : text().undo());
            case 'y': return edited(text().redo());
            case 'v': paste(); return true;
            case 'x': if (shift) { command(Command::Strike); return true; } cut_selection(); return true;
            case 'b': if (!shift) return false; command(Command::Bold); return true;
            case 'i': if (!shift) return false; command(Command::Italic); return true;
            case 'k': command(shift ? Command::Code : Command::Link); return true;
            default: break;
        }
    }
    if (e.mods.alt && cell_at(text().doc, text().focus)) { // table shortcuts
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
            const TextRange selected = text().selection();
            goal_x_ = -1;
            if (!selected.empty() && !shift && !ctrl) place_caret(forward ? selected.end : selected.begin, false);
            else place_caret(ctrl ? text().next_word(text().focus, forward) : text().next_stop(text().focus, forward), shift);
            return true;
        }
        case kKeyUp:
        case kKeyDown:
            if (ctrl) move_by_paragraph(e.key == kKeyDown, shift);
            else move_vertically(e.key == kKeyDown, shift);
            return true;
        case kKeyPageUp:
        case kKeyPageDown: move_vertically(e.key == kKeyPageDown, shift, page); return true;
        case kKeyHome:
        case kKeyEnd:
            goal_x_ = -1;
            if (ctrl) place_caret(e.key == kKeyEnd ? (uint32_t)text().doc.text.size() : 0, shift);
            else move_to_line_edge(e.key == kKeyEnd, shift);
            return true;
        case kKeyReturn: return edited(shift ? text().edit(insert_line_break) : text().enter());
        case kKeyBackspace:
        case kKeyDelete: {
            const bool forward = e.key == kKeyDelete;
            if (ctrl && text().selection().empty()) text().set_caret(text().next_word(text().focus, forward), true);
            return edited(text().edit(forward ? erase_forward : erase_backward));
        }
        case kKeyTab: {
            if (const auto cell = cell_at(text().doc, text().focus)) {
                const Block &table = text().doc.blocks[block_at(text().doc, text().focus)];
                if (!shift && *cell + 1 == table.last) { command(Command::RowBelow); return true; }
                if (shift && *cell == table.first) return true;
                const Cell &next = text().doc.cells[shift ? *cell - 1 : *cell + 1];
                goal_x_ = -1;
                place_caret(text().doc.spans[next.first_span].begin, false);
                return true;
            }
            if (text().edit([&](const EditContext &c) { return indent_item(c, shift); })) return edited(true);
            const bool code = !text().doc.blocks.empty() && text().doc.blocks[block_at(text().doc, text().focus)].kind == BlockKind::Code;
            if (!shift && (code || text().doc.plain)) text().type(code ? "    " : "  ");
            return edited(true);
        }
        case kKeyEscape:
            if (find_open_) return false;
            if (!text().selection().empty()) place_caret(text().focus, false);
            return true;
        default: break;
    }
    if (ctrl || e.mods.alt || e.mods.super || e.key >= kKeyEscape || e.key < ' ') return false;
    std::string typed;
    append_utf8(typed, e.key);
    edited(text().type(typed));
    open_suggestions();
    return true;
}

void App::command(Command command) {
    constexpr Style kStyles[] = {kBold, kItalic, kStrike, kCode};
    const auto index = (size_t)command;
    goal_x_ = -1;
    field_ = Field::None;
    if (command == Command::Link) return start_link();
    if (command == Command::Table) text().edit(insert_table);
    else if (command == Command::Rule) text().edit(insert_rule);
    else if (command <= Command::Code) {
        edit_markup([&](const EditContext &c) { return toggle_style(c, kStyles[index]); });
    } else if (command <= Command::CodeBlock) text().edit([&](const EditContext &c) { return toggle_row_style(c, (RowStyle)(index - (size_t)Command::Heading1)); });
    else text().edit([&](const EditContext &c) { return edit_table(c, (TableEdit)(index - (size_t)Command::RowAbove)); });
    sync(true);
}

void App::paste() {
    if (!window_) return;
    TextFormat format;
    const std::string pasted = decode_text(window_->clipboard_text(), format); // normalizes line ends
    if (pasted.empty()) return;
    dirty_ = true;
    goal_x_ = -1;
    if (!edit_markup([&](const EditContext &c) { return paste_link(c, pasted); })) text().edit([&](const EditContext &c) { return insert_text(c, pasted); });
    sync(true);
}
