// What differs from the last commit: comparing while typing, going from change to change and taking one back.
#include "app.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr size_t kMaxComparedBytes = 4u << 20;
constexpr float kPeekTextSize = 13, kPeekLineHeight = 1.55f;
constexpr float kShownChangeHeight = 0.25f; // where a change comes to stand, as a share of the window

} // namespace

void App::set_committed(std::optional<std::string> text) {
    if (text == committed_) return;
    committed_ = std::move(text);
    compare_with_commit();
    place_change_marks();
    dirty_ = true;
}

void App::compare_with_commit() {
    peek_.reset(); // it is about a change that may be gone
    changes_.clear();
    if (!committed_ || !editing() || std::max(committed_->size(), editor_.source().size()) > kMaxComparedBytes) return;
    changes_ = changed_lines(Lines(*committed_), Lines(editor_.source()));
}

void App::place_change_marks() {
    change_marks_.clear();
    if (showing_board()) peek_.reset();
    if (changes_.empty() || showing_board() || layout_.blocks.size() != editor_.doc.blocks.size()) return;
    change_marks_ = place_changes(editor_.doc, layout_, Lines(*committed_), Lines(editor_.source()), changes_);
    if (peek_) layout_peek();
}

// ---- Looking at one change ----

void App::show_change(size_t index) {
    if (index >= change_marks_.size()) return;
    const LineChange &change = changes_[index];
    const Lines before(*committed_), after(editor_.source());
    std::string text(before.slice(change.before.begin, change.before.end));
    if (!change.before.empty() && !change.after.empty()) text += '\n';
    text += after.slice(change.after.begin, change.after.end);
    peek_ = Peek{.change = index, .removed = change.before.size(), .doc = parse_document("change.txt", std::move(text), {.editable = true})};
    if (change.before.size() == change.after.size()) for (uint32_t i = 0; i < change.before.size(); i++) { // most likely the same lines
        const ChangedPart part = changed_part(before[change.before.begin + i], after[change.after.begin + i]);
        const uint32_t old_begin = peek_->doc.blocks[i].text_begin, new_begin = peek_->doc.blocks[peek_->removed + i].text_begin;
        peek_->changed.push_back({old_begin + part.before.begin, old_begin + part.before.end});
        peek_->changed.push_back({new_begin + part.after.begin, new_begin + part.after.end});
    }
    layout_peek();
    hide_tooltip();
    dirty_ = true;
}

void App::layout_peek() {
    const float size = px(kPeekTextSize);
    peek_->layout = layout_document(peek_->doc, fonts_, {.width = columns().text_width - px(kPeekSignWidth + kPeekPadding), .text_size = size, .line_height = std::round(size * kPeekLineHeight), .typeface = Typeface::Mono, .unit = scale_});
}

// From the one that is shown, or else from the caret; after the last one comes the first.
void App::step_change(bool forward) {
    const size_t count = change_marks_.size();
    if (!count) { if (has_document() && !showing_board()) notify("No changes since the last commit"); return; }
    const auto next = [&] {
        if (peek_) return (peek_->change + (forward ? 1 : count - 1)) % count;
        const auto line = (uint32_t)std::ranges::count(editor_.source().substr(0, editor_.caret_source()), '\n');
        const auto behind = std::ranges::partition_point(changes_, [&](const LineChange &c) { return forward ? std::max(c.after.end, c.after.begin + 1) <= line : c.after.begin <= line; });
        const auto index = (size_t)(behind - changes_.begin());
        return forward ? index % count : (index + count - 1) % count;
    };
    show_change(next());
    const ChangeMark &mark = change_marks_[peek_->change];
    scroll_to(mark.top + px(kPagePadding) - viewport_height() * kShownChangeHeight, true);
}

void App::revert_change() {
    if (!peek_ || !editing()) return;
    const Patch patch = restoring_patch(Lines(*committed_), Lines(editor_.source()), changes_[peek_->change]);
    editor_.edit([&](const EditContext &c) -> EditResult {
        const size_t caret = c.caret_source <= patch.begin ? c.caret_source : c.caret_source < patch.end ? patch.begin : c.caret_source - (patch.end - patch.begin) + patch.text.size();
        return Edited{apply(c.source, {patch}), caret};
    });
    goal_x_ = -1;
    sync(false);
}
