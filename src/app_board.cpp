// Kanban boards: opening and editing cards, moving them, and turning all of that into edits of the file.
#include "app.h"
#include "file_ops.h"
#include "file_store.h"
#include "paths.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr int64_t kAutosaveDelayMs = 1500;
constexpr float kDragThreshold = 5;
constexpr float kLineHeight = 1.45f, kWindowTextSize = 15, kWindowLineHeight = 1.7f;

std::string first_line(std::string_view text) { return std::string(text.substr(0, text.find('\n'))); }

// "---" on a line of its own separates a card from its details, also while typing one.
std::pair<std::string, std::string> split_card(std::string_view source) {
    for (size_t at = source.find("\n---"); at != source.npos; at = source.find("\n---", at + 1)) {
        const size_t end = at + 4;
        if (end == source.size() || source[end] == '\n') return {std::string(source.substr(0, at)), std::string(source.substr(end))};
    }
    return {std::string(source), {}};
}

} // namespace

// ---- Layout ----

LayoutStyle App::card_style(bool in_window) const {
    if (in_window) {
        const float size = card_px(kWindowTextSize);
        return {.width = card_window().w - 2 * card_px(kCardWindowPadding), .text_size = size, .line_height = std::round(size * kWindowLineHeight), .unit = card_px(1)};
    }
    const float size = card_px(kCardTextSize);
    return {.width = std::floor(card_px(kColumnWidth - 2 * (kColumnPadding + kCardPadding))), .text_size = size, .line_height = std::round(size * kLineHeight), .unit = card_px(1)};
}

void App::layout_board() {
    const std::string path = card_path();
    const LayoutStyle style = card_style(false);
    std::vector<ColumnView> before = std::move(board_.columns);
    board_.columns.clear();
    for (size_t c = 0; c < board_model_->columns.size(); c++) {
        const BoardColumn &column = board_model_->columns[c];
        ColumnView view;
        if (c < before.size()) { view.scroll = before[c].scroll; view.area = before[c].area; }
        for (size_t i = 0; i < column.cards.size(); i++) {
            const BoardCard &card = column.cards[i];
            CardView &shown = view.cards.emplace_back();
            shown.doc = parse_document(path, card.text);
            shown.layout = layout_document(shown.doc, fonts_, style);
            if (c < before.size() && i < before[c].cards.size()) shown.area = before[c].cards[i].area;
            if (card.details.empty()) continue;
            const Document details = parse_document(path, card.details);
            for (const Block &block : details.blocks) if (block.kind != BlockKind::Table && block.kind != BlockKind::Image && shown.preview.empty()) shown.preview = first_line(details.block_text(block));
            if (shown.preview.empty()) shown.preview = "Details";
        }
        board_.columns.push_back(std::move(view));
    }
    if (board_.open) layout_open_card();
}

void App::layout_open_card() {
    board_.layout = layout_document(board_.editor.doc, fonts_, card_style(board_.open->window));
    board_.laid_out_revision = board_.editor.revision;
}

Rect App::card_window() const {
    constexpr float kWidth = 660, kMinHeight = 300, kMaxHeight = 680, kHeightShare = 0.62f, kMargin = 20;
    const float width = std::min(card_px(kWidth), (float)width_ - px(kMargin));
    const float height = std::min(std::clamp((float)height_ * kHeightShare, px(kMinHeight), card_px(kMaxHeight)), (float)height_ - px(kMargin));
    return {std::round(((float)width_ - width) / 2), std::round(((float)height_ - height) / 2), std::round(width), std::round(height)};
}

std::string App::card_path() const { return join_path(parent_path(editor_.path()), "card.md"); } // never written; links and images start from it

// ---- Open card ----

void App::open_card(CardPlace place, bool in_window, std::optional<std::pair<float, float>> click) {
    close_card(true);
    if (!board_model_ || place.column >= board_model_->columns.size() || place.card >= board_model_->columns[place.column].cards.size()) return;
    const BoardCard &card = board_model_->columns[place.column].cards[place.card];
    const std::string &source = in_window ? card.details : card.text;
    board_.open = OpenCard{.place = place, .window = in_window, .text = card.text, .details = card.details, .stored_title = first_line(card.text), .stored_source = source, .click = click};
    board_.editor.begin_text(card_path(), source);
    board_.window_scroll = 0;
    field_ = Field::None;
    field(Field::CardTitle).set(first_line(card.text));
    goal_x_ = -1;
    layout_open_card();
    dirty_ = true;
}

bool App::card_changed() const {
    return board_.open && (board_.editor.source() != board_.open->stored_source || (board_.open->window && fields_[(size_t)Field::CardTitle].text != board_.open->stored_title));
}

// Writes the open card into the file's text; it stays open.
void App::store_card() {
    if (!card_changed()) return;
    OpenCard &open = *board_.open;
    const std::string &source = board_.editor.source(), title = field(Field::CardTitle).text;
    open.stored_source = source;
    open.stored_title = title;
    if (open.window) {
        const std::string more = open.text.substr(first_line(open.text).size());
        return write_card(title.find_first_not_of(' ') == title.npos ? open.text : title + more, source);
    }
    auto [text, details] = split_card(source);
    if (!details.empty() && !open.details.empty()) details += "\n\n";
    write_card(text, details + open.details);
}

void App::write_card(const std::string &text, const std::string &details) {
    const bool was_marko = board_model_->marko;
    const CardPlace place = board_.open->place;
    edit_board([&](std::string_view source) { return set_card(source, place, text, details); });
    if (!was_marko && board_model_ && board_model_->marko) notify("Cards with details need Marko's format; Obsidian will not show this file as a board");
}

void App::close_card(bool keep) {
    if (!board_.open) return;
    if (keep) store_card();
    else if (board_.open->stored_source != board_.open->text) write_card(board_.open->text, board_.open->details);
    forget_card();
}

void App::forget_card() {
    if (field_ == Field::CardTitle || (field_ == Field::Link && board_.open)) field_ = Field::None;
    if (drag_ == Drag::Select && board_.open) drag_ = Drag::None;
    if (board_.open) close_suggestions();
    board_.open.reset();
    board_.editor.close();
    board_.layout = {};
    dirty_ = true;
}

// The counterpart of sync_document.
void App::sync_card(bool follow_caret) {
    dirty_ = true;
    if (board_.laid_out_revision != board_.editor.revision) layout_open_card();
    if (card_changed()) arm(Timer::Autosave, kAutosaveDelayMs);
    const auto caret = follow_caret ? caret_rect() : std::nullopt;
    if (!caret || board_.open->click) return;
    const float margin = card_px(8), top = board_.y + caret->y - margin, bottom = board_.y + caret->y + caret->h + margin;
    const float by = top < board_.visible.y ? top - board_.visible.y : std::max(0.0f, bottom - board_.visible.y - board_.visible.h);
    (board_.open->window ? board_.window_scroll : board_.columns[board_.open->place.column].scroll) += by; // limited when drawing
    board_.y -= by;
}

bool App::card_key(const Event &e) {
    const bool window = board_.open->window;
    if (e.key == kKeyEscape) { close_card(window); return true; }
    if (e.key == kKeyReturn && e.mods.ctrl) { close_card(true); return true; }
    if (field_ != Field::CardTitle || (e.key != kKeyTab && e.key != kKeyReturn)) return false;
    field_ = Field::None;
    return true;
}

// ---- Board ----

bool App::edit_board(const std::function<BoardEdit(std::string_view)> &edit) {
    const bool changed = editor_.edit([&](const EditContext &c) -> EditResult {
        auto next = edit(c.source);
        if (!next) return {};
        const size_t caret = std::min(c.caret_source, next->size());
        return Edited{std::move(*next), caret};
    });
    if (changed) sync_document(false);
    return changed;
}

// Before anything else happens to the file.
void App::finish_board_input() {
    if (field_ == Field::NewCard || field_ == Field::NewColumn) blur();
    store_card();
}

void App::reset_board() {
    forget_card();
    board_ = {};
    if (drag_ == Drag::Card) drag_ = Drag::None;
}

void App::toggle_board_text() {
    finish_board_input();
    reset_board();
    if (find_open_) close_find();
    board_as_text_ = !board_as_text_;
    scroll_ = scroll_target_ = 0;
    document_changed();
}

void App::start_new_card(size_t column, bool on_top) {
    close_card(true);
    board_.new_card_column = column;
    board_.new_card_on_top = on_top;
    field(Field::NewCard).set("");
    focus(Field::NewCard);
    if (!on_top) board_.columns[column].scroll = 1e6f; // limited when drawing
    else board_.columns[column].scroll = 0;
}

void App::start_new_column() {
    close_card(true);
    field(Field::NewColumn).set("");
    focus(Field::NewColumn);
}

void App::drag_card(const Event &e) {
    CardDrag &drag = *board_.drag;
    if (std::hypot(e.x - drag.start_x, e.y - drag.start_y) > px(kDragThreshold)) drag.moving = true;
    drag.before.reset();
    for (size_t c = 0; drag.moving && c < board_.columns.size(); c++) {
        const ColumnView &column = board_.columns[c];
        if (e.x < column.area.x || e.x >= column.area.x + column.area.w || e.y < content_top()) continue;
        size_t before = 0;
        if (!board_model_->columns[c].collapsed) while (before < column.cards.size() && e.y >= column.cards[before].area.y + column.cards[before].area.h / 2) before++;
        drag.before = CardPlace{c, before};
    }
}

void App::drop_card() {
    if (!board_.drag) return;
    const CardDrag drag = *std::exchange(board_.drag, {});
    dirty_ = true;
    if (!drag.moving) return open_card(drag.card, false, std::pair{drag.start_x, drag.start_y});
    if (drag.before) edit_board([&](std::string_view source) { return move_card(source, drag.card, *drag.before); });
}

bool App::board_wheel(const Event &e, float amount) {
    if (board_.open && board_.open->window) { if (!e.horizontal) board_.window_scroll += amount; return true; }
    if (!e.horizontal && !e.mods.shift) {
        for (ColumnView &column : board_.columns) if (column.overflow > 0 && column.area.contains(e.x, e.y)) { column.scroll += amount; return true; }
    }
    board_.scroll += amount;
    return true;
}

void App::create_board(const std::string &directory) {
    const std::string path = join_path(directory, free_name(directory, "Kanban", ".md"));
    std::string error;
    size_t hash = 0;
    if (!create_file(path, error) || !write_text_file(path, new_board(), {}, hash, error)) return notify(error);
    tree_.refresh();
    tree_changed();
    leave_document([this, path] {
        park_tab();
        tabs_.open(path, true);
        show_tab();
        start_rename(tabs_.active);
    });
}
