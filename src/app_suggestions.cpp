// The list of notes that opens while a [[link]] is typed.
#include "app.h"
#include "paths.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr size_t kMaxShown = 8;
constexpr int kListStepMs = 8;

} // namespace

// Only typing opens the list. Once dismissed it stays away until other brackets are typed.
void App::open_suggestions() {
    const auto query = note_query(text().context());
    if (!query || suggestions_ || (query->begin == dismissed_link_ && !query->text.empty())) return;
    dismissed_link_ = kNone;
    suggestions_.emplace().begin = query->begin;
    suggestions_->list.start(tree_.root().empty() ? std::string(parent_path(editor_.path())) : tree_.root());
    continue_suggestions();
}

void App::continue_suggestions() {
    if (!suggestions_) return;
    suggestions_->list.step(kListStepMs);
    if (suggestions_->list.running()) arm(Timer::Suggestions, 0);
    update_suggestions();
}

// After every change of the text or caret.
void App::update_suggestions() {
    if (!suggestions_) return;
    const auto query = note_query(text().context());
    if (!query || query->begin != suggestions_->begin) return close_suggestions();
    std::vector<std::string> notes = best_notes(suggestions_->list.notes(), query->text, kMaxShown);
    if (notes != suggestions_->shown) suggestions_->selected = 0;
    suggestions_->shown = std::move(notes);
    dirty_ = true;
}

void App::close_suggestions() {
    if (!suggestions_) return;
    suggestions_.reset();
    disarm(Timer::Suggestions);
    dirty_ = true;
}

void App::choose_suggestion(size_t index) {
    if (!suggestions_ || index >= suggestions_->shown.size()) return;
    const std::string target = note_target(suggestions_->list.notes(), suggestions_->shown[index]);
    close_suggestions();
    text().edit([&](const EditContext &c) { return complete_note(c, target); });
    goal_x_ = -1;
    sync(true);
}

bool App::suggestion_key(const Event &e) {
    if (!suggestions_ || suggestions_->shown.empty() || field_ != Field::None || e.mods.ctrl || e.mods.alt || e.mods.shift) return false;
    const size_t count = suggestions_->shown.size();
    switch (e.key) {
        case kKeyUp: suggestions_->selected = (suggestions_->selected + count - 1) % count; return true;
        case kKeyDown: suggestions_->selected = (suggestions_->selected + 1) % count; return true;
        case kKeyReturn:
        case kKeyTab: choose_suggestion(suggestions_->selected); return true;
        case kKeyEscape: dismissed_link_ = suggestions_->begin; close_suggestions(); return true;
        default: return false;
    }
}

void App::draw_suggestions(Canvas &canvas) {
    const auto caret = caret_rect();
    if (!caret || suggestions_->shown.empty()) return;
    const float row = px(28), padding = px(5), gap = px(4), size = px(kUiTextSize);
    const float width = std::min(px(340), (float)width_ - px(8)), height = (float)suggestions_->shown.size() * row + 2 * padding;
    const Run *const run = caret_run();
    const uint32_t link = std::max(run->begin, text_from_source(text().doc, suggestions_->begin)); // so the list stays in place while typing
    const float x = text_x(text().doc, fonts_, *run, std::min(link, text().focus)) + (board_.open ? board_.x : 0), top = caret->y + (board_.open ? board_.y : content_top() + px(kPagePadding) - scroll_), below = top + caret->h + gap;
    const float y = below + height > (float)height_ ? top - gap - height : below;
    const Rect box{std::round(std::clamp(x, px(4), std::max(px(4), (float)width_ - width - px(4)))), std::round(std::max(px(4), y)), width, height};
    draw_popup(canvas, box, px(8));
    hits_.push_back({Action::Blocked, 0, box, {}});
    for (uint32_t i = 0; i < suggestions_->shown.size(); i++) {
        const std::string_view note = suggestions_->shown[i], name = file_stem(file_name(note)), folder = parent_path(note);
        const Rect r{box.x + padding, box.y + padding + (float)i * row, box.w - 2 * padding, row};
        const bool chosen = i == suggestions_->selected;
        if (chosen || hovered(r)) canvas.fill_round(r, px(5), theme()[chosen ? Role::Active : Role::Hover]);
        const float space = r.w - px(20), name_width = std::min(std::ceil(label_width(name, Face::Sans, size)) + 1, space);
        draw_label_in(canvas, name, {r.x + px(10), r.y, name_width, r.h}, Face::Sans, size, theme()[chosen ? Role::Accent : Role::Text]);
        if (const float left = space - name_width - px(10); left > px(30)) draw_label_in(canvas, folder, {r.x + px(20) + name_width, r.y, left, r.h}, Face::Sans, px(kUiTextSize - 1.5f), theme()[Role::Muted]);
        hits_.push_back({Action::Suggestion, i, r, {}});
    }
}
