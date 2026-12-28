// The outline beside the text and the home page.
#include "app.h"
#include "paths.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kIndent = 12, kFoldSize = 18;
constexpr float kCardWidth = 220, kCardHeight = 52, kCardGap = 12;
constexpr size_t kMaxCardColumns = 3;

} // namespace

void App::draw_outline(Canvas &canvas) {
    const Columns column = columns();
    if (column.outline_width <= 0) return;
    const float row = px(kOutlineRowHeight), size = px(kUiTextSize), padding = px(12);
    const Rect area{column.outline_x, content_top(), column.outline_width, viewport_height()};
    uint8_t shallowest = 6;
    for (const uint32_t h : headings_) shallowest = std::min(shallowest, editor_.doc.blocks[h].level);

    struct Row { size_t heading; bool parent, folded; };
    std::vector<Row> rows;
    uint8_t folded_level = UINT8_MAX; // headings deeper than this are inside a closed one
    for (size_t i = 0; i < headings_.size(); i++) {
        const Block &block = editor_.doc.blocks[headings_[i]];
        if (block.level > folded_level) continue;
        const bool parent = i + 1 < headings_.size() && editor_.doc.blocks[headings_[i + 1]].level > block.level;
        const bool folded = parent && !folded_.empty() && folded_.contains(editor_.doc.block_text(block));
        folded_level = folded ? block.level : UINT8_MAX;
        rows.push_back({i, parent, folded});
    }
    outline_scroll_ = std::clamp(outline_scroll_, 0.0f, std::max(0.0f, (float)rows.size() * row + 2 * padding - area.h));
    canvas.set_clip(area);
    const size_t current = current_heading();
    for (size_t i = (size_t)(outline_scroll_ / row); i < rows.size(); i++) {
        const Rect item{area.x, area.y + padding + (float)i * row - outline_scroll_, area.w, row};
        if (item.y > (float)height_) break;
        const uint32_t block_index = headings_[rows[i].heading];
        const Block &block = editor_.doc.blocks[block_index];
        const float indent = px(kIndent) * (float)(block.level - shallowest);
        for (int depth = 0; depth < block.level - shallowest; depth++) canvas.fill({std::round(item.x + px(kIndent) * (float)depth + px(8)), item.y, 1, row}, theme()[Role::Border]);
        const Rect fold{item.x + indent, item.y, px(kFoldSize), row}, text{fold.x + fold.w, item.y, item.w - indent - fold.w, row};
        const Rect visible{text.x, std::max(text.y, area.y), text.w, text.y + text.h - std::max(text.y, area.y)};
        const bool active = rows[i].heading == current;
        draw_label_in(canvas, editor_.doc.block_text(block), text, Face::Sans, size, theme()[active ? Role::Accent : hovered(visible) ? Role::Text : Role::Secondary]);
        if (visible.h <= 0) continue;
        hits_.push_back({Action::Heading, block_index, visible, {}});
        if (!rows[i].parent) continue;
        draw_icon(canvas, rows[i].folded ? Icon::ChevronRight : Icon::ChevronDown, fold, px(12), theme()[hovered(fold) ? Role::Text : Role::Muted]);
        hits_.push_back({Action::Fold, block_index, {fold.x, visible.y, fold.w, visible.h}, {}});
    }
    canvas.reset_clip();
}

void App::draw_home(Canvas &canvas) {
    // Centered in the window like the text, unless the sidebar leaves too little room for that.
    const float covered = sidebar_width(), centered = (float)width_ - 2 * covered, wanted = (float)kMaxCardColumns * px(kCardWidth + kCardGap) + px(kCardGap);
    const float left = centered >= wanted ? covered : content_left(), right = centered >= wanted ? (float)width_ - covered : content_right();
    const Rect area{left, content_top(), right - left, viewport_height()};
    const Session &session = store_.data();
    canvas.set_clip(area);
    const float size = px(kUiTextSize + 1), height = px(34), padding = px(18), gap = px(10), icon = px(24);
    struct Button { Icon icon; std::string_view label; Action action; bool primary; };
    static constexpr Button kButtons[] = {{Icon::Folder, "Open folder", Action::PickFolder, true}, {Icon::File, "Open file", Action::PickFile, true}, {Icon::Plus, "New file", Action::NewTab, false}, {Icon::Board, "New board", Action::NewBoard, false}};
    float total = -gap;
    for (const Button &b : kButtons) total += label_width(b.label, Face::Sans, size) + 2 * padding + icon + gap;
    float y = area.y + px(64) - home_scroll_, x = area.x + (area.w - total) / 2;
    const float top = y;
    for (const Button &b : kButtons) {
        const Rect r{std::round(x), std::round(y), label_width(b.label, Face::Sans, size) + 2 * padding + icon, height};
        const Color ink = b.primary ? theme()[Role::Canvas] : theme()[Role::Text];
        if (!b.primary) canvas.fill_round({r.x - 1, r.y - 1, r.w + 2, r.h + 2}, px(7), theme()[Role::BorderStrong]);
        canvas.fill_round(r, px(6), b.primary ? with_alpha(theme()[Role::Accent], hovered(r) ? 0.85f : 1.0f) : theme()[hovered(r) ? Role::Hover : Role::Surface]);
        draw_icon(canvas, b.icon, {r.x + padding - px(4), r.y, px(16), r.h}, px(16), ink);
        draw_label_in(canvas, b.label, {r.x + padding + icon - px(4), r.y, r.w, r.h}, Face::Sans, size, ink);
        hits_.push_back({b.action, 0, r, {}});
        x += r.w + gap;
    }
    y += height + px(40);
    y = draw_cards(canvas, "Recent folders", session.recent_folders, true, area, y);
    y = draw_cards(canvas, "Recent files", session.recent_files, false, area, y);
    const float overflow = std::max(0.0f, y - top + px(64) - area.h), limited = std::clamp(home_scroll_, 0.0f, overflow);
    if (limited != home_scroll_) { home_scroll_ = limited; dirty_ = true; } // corrected in the next frame
    canvas.reset_clip();
}

// Returns where the next section starts.
float App::draw_cards(Canvas &canvas, std::string_view title, const std::vector<std::string> &paths, bool folders, const Rect &area, float y) {
    const float left = area.x, available = area.w, card = px(kCardWidth), height = px(kCardHeight), gap = px(kCardGap);
    if (paths.empty() && folders) return y;
    const float title_size = px(kUiTextSize + 1), title_width = label_width(title, Face::Bold, title_size);
    draw_label(canvas, title, left + (available - title_width) / 2, y + title_size, title_width + 1, Face::Bold, title_size, theme()[Role::Secondary]);
    y += px(34);
    if (paths.empty()) {
        constexpr std::string_view kHint = "Files you open will appear here.";
        const float width = label_width(kHint, Face::Sans, title_size);
        draw_label(canvas, kHint, left + (available - width) / 2, y + title_size, width + 1, Face::Sans, title_size, theme()[Role::Muted]);
        return y + px(40);
    }
    const size_t per_row = std::clamp<size_t>((size_t)((available - gap) / (card + gap)), 1, std::min(kMaxCardColumns, paths.size()));
    const float start = std::round(left + (available - (float)per_row * (card + gap) + gap) / 2);
    for (size_t i = 0; i < paths.size(); i++) {
        const Rect r{start + (float)(i % per_row) * (card + gap), std::round(y + (float)(i / per_row) * (height + gap)), card, height};
        const bool over = hovered(r);
        canvas.fill_round({r.x - 1, r.y - 1, r.w + 2, r.h + 2}, px(9), theme()[over ? Role::Accent : Role::BorderStrong]);
        canvas.fill_round(r, px(8), theme()[Role::Surface]);
        draw_icon(canvas, folders ? Icon::Folder : Icon::File, {r.x + px(12), r.y, px(22), r.h}, px(22), theme()[Role::Muted]);
        const float text_x = r.x + px(46), text_width = r.w - px(46 + 24);
        draw_label(canvas, file_name(paths[i]), text_x, r.y + px(22), text_width, Face::Sans, px(kUiTextSize), theme()[Role::Text]);
        draw_label(canvas, shortened_path(paths[i]), text_x, r.y + px(39), text_width, Face::Sans, px(kUiTextSize - 2), theme()[Role::Muted]);
        hits_.push_back({folders ? Action::RecentFolder : Action::RecentFile, (uint32_t)i, r, {}});
        if (!over) continue;
        const Rect forget{r.x + r.w - px(22), r.y + px(4), px(18), px(18)};
        draw_icon(canvas, Icon::Cross, forget, px(11), theme()[hovered(forget) ? Role::Text : Role::Muted]);
        hits_.push_back({folders ? Action::ForgetFolder : Action::ForgetFile, (uint32_t)i, forget, "Remove from this list"});
    }
    return y + std::ceil((float)paths.size() / (float)per_row) * (height + gap) + px(24);
}
