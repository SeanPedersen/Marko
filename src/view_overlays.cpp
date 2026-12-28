// What lies on top of everything else: notices, tooltips, questions and settings.
#include "paths.h"
#include "app.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace {

constexpr Color kDim = 0x66000000;

} // namespace

void App::draw_notice(Canvas &canvas) {
    const float size = px(kUiTextSize), height = px(34), width = std::min(label_width(notice_, Face::Sans, size) + px(32), (float)width_ - px(20));
    const Rect box{std::round(((float)width_ - width) / 2), (float)height_ - height - px(20), width, height};
    canvas.fill_round(box, px(8), theme()[Role::Text]);
    draw_label_in(canvas, notice_, {box.x + px(16), box.y, width - px(28), height}, Face::Sans, size, theme()[Role::Canvas]);
}

void App::draw_tooltip(Canvas &canvas) {
    const Hit *hit = hit_at(mouse_x_, mouse_y_);
    if (!hit || hit->tip.empty()) return;
    const std::string tip = shortcut_label(hit->tip);
    const float size = px(kUiTextSize - 1), height = px(24), width = label_width(tip, Face::Sans, size) + px(16);
    const float below = hit->rect.y + hit->rect.h + px(6), y = below + height > (float)height_ ? hit->rect.y - height - px(6) : below;
    const float x = std::clamp(hit->rect.x + (hit->rect.w - width) / 2, px(4), std::max(px(4), (float)width_ - width - px(4)));
    draw_popup(canvas, {std::round(x), std::round(y), std::ceil(width), height}, px(5));
    draw_label_in(canvas, tip, {std::round(x) + px(8), std::round(y), width, height}, Face::Sans, size, theme()[Role::Text]);
}

void App::draw_dialog(Canvas &canvas) {
    struct Question { std::string_view title, body; std::string_view buttons[3]; }; // see answer_dialog
    static constexpr Question kQuestions[] = {
        {},
        {"Save your changes?", "Your edits will be lost if you don't save them.", {"Save", "Discard", "Cancel"}},
        {"The file changed on disk", "Another program changed it, and you have unsaved edits.", {"Keep mine", "Load from disk", "Cancel"}},
        {"The file was deleted", "Its text only exists in this window now.", {"Save it again", "Discard", "Cancel"}},
        {"Revert this file?", "Everything since the last commit will be lost.", {"Keep changes", "Revert"}},
        {"Delete this card?", "Ctrl+Z on the board brings it back.", {"Keep it", "Delete"}},
        {"Delete this column and all its cards?", "Ctrl+Z on the board brings them back.", {"Keep it", "Delete"}},
        {"Create this note?", "", {"Create", "Cancel"}}};
    const Question &question = kQuestions[(size_t)dialog_];
    const std::string &missing = missing_note_.path;
    const std::string body = dialog_ != Dialog::CreateNote ? shortcut_label(question.body) : is_inside(missing, tree_.root()) ? missing.substr(parent_path(tree_.root()).size() + !is_root(parent_path(tree_.root()))) : missing;
    const float width = std::min(px(430), (float)width_ - px(20)), height = px(150);
    const Rect box{std::round(((float)width_ - width) / 2), std::round(((float)height_ - height) / 2), width, height};
    cover(Action::Blocked);
    canvas.fill({0, 0, (float)width_, (float)height_}, kDim);
    draw_popup(canvas, box, px(10));
    draw_label(canvas, question.title, box.x + px(20), box.y + px(34), width - px(40), Face::Bold, px(15), theme()[Role::Text]);
    draw_label(canvas, body, box.x + px(20), box.y + px(64), width - px(40), Face::Sans, px(kUiTextSize), theme()[Role::Secondary]);
    float x = box.x + px(16);
    for (uint32_t i = 0; i < 3 && !question.buttons[i].empty(); i++) x = text_button(canvas, question.buttons[i], x, box.y + height - px(46), px(30), {.action = Action::DialogButton, .index = i}, i == 0) + px(8);
}

// Rows and options are numbered as in choose_setting.
void App::draw_settings(Canvas &canvas) {
    static constexpr std::string_view kThemes5[] = {"White", "Paper", "Warm", "Night", "Black"}, kWidths[] = {"Default", "Compact", "Wide", "Full"}, kTypefaces[] = {"Sans", "Serif", "Mono"},
        kSizes[] = {"Smaller", "Larger", "Default"}, kSides[] = {"Left", "Right"};
    struct Row { std::string title; std::span<const std::string_view> options; uint32_t chosen; };
    const Settings &s = settings();
    constexpr uint32_t kNoChoice = UINT32_MAX;
    const uint32_t text_size = s.text_size ? s.text_size : (uint32_t)kTextSize;
    const Row rows[] = {
        {"Theme", kThemes5, s.theme}, {"Text width", kWidths, (uint32_t)s.column_width}, {"Font", kTypefaces, (uint32_t)s.typeface},
        {"Font size: " + std::to_string(text_size), kSizes, s.text_size ? kNoChoice : 2}, {"Files", kSides, s.sidebar_right}, {"Outline", kSides, s.outline_right}};
    const float width = std::min(px(460), (float)width_ - px(20)), row_height = px(44), header = px(52), height = header + (float)std::size(rows) * row_height + px(12), size = px(kUiTextSize);
    const Rect box{std::round(((float)width_ - width) / 2), std::round(std::max(px(4), ((float)height_ - height) / 2)), width, height};
    cover(Action::CloseSettings);
    canvas.fill({0, 0, (float)width_, (float)height_}, kDim);
    draw_popup(canvas, box, px(10));
    hits_.push_back({Action::Blocked, 0, box, {}});
    draw_label_in(canvas, "Settings", {box.x + px(20), box.y, width, header}, Face::Bold, px(15), theme()[Role::Text]);
    icon_button(canvas, {box.x + width - px(40), box.y + px(13), px(26), px(26)}, {.icon = Icon::Cross, .action = Action::CloseSettings});
    for (uint32_t r = 0; r < std::size(rows); r++) {
        const float y = box.y + header + (float)r * row_height, left = box.x + px(130), segment = std::floor((width - px(150)) / (float)rows[r].options.size());
        draw_label_in(canvas, rows[r].title, {box.x + px(20), y, px(108), px(32)}, Face::Sans, size, theme()[Role::Secondary]);
        canvas.fill_round({left, y, segment * (float)rows[r].options.size(), px(32)}, px(6), theme()[Role::Hover]);
        for (uint32_t o = 0; o < rows[r].options.size(); o++) {
            const Rect option{left + (float)o * segment, y, segment, px(32)};
            const bool chosen = o == rows[r].chosen;
            if (chosen || hovered(option)) canvas.fill_round({option.x + px(2), option.y + px(2), option.w - px(4), option.h - px(4)}, px(5), theme()[chosen ? Role::Canvas : Role::BorderStrong]);
            const std::string_view label = rows[r].options[o];
            draw_label_in(canvas, label, {option.x + std::max(px(2), (segment - label_width(label, Face::Sans, size)) / 2), y, segment, px(32)}, Face::Sans, size, theme()[chosen ? Role::Accent : Role::Secondary]);
            hits_.push_back({Action::Setting, r << 8 | o, option, {}});
        }
    }
}

void App::draw_picker(Canvas &canvas) {
    const bool folders = picker_.for_folders();
    const float width = std::min(px(540), (float)width_ - px(20)), row = px(kPickerRowHeight), list_height = px(kPickerListHeight), padding = px(16), size = px(kUiTextSize);
    const float height = px(118) + list_height + (folders ? px(52) : px(12));
    const Rect box{std::round(((float)width_ - width) / 2), std::round(std::max(px(4), ((float)height_ - height) / 2)), width, height};
    cover(Action::ClosePicker);
    canvas.fill({0, 0, (float)width_, (float)height_}, kDim);
    draw_popup(canvas, box, px(10));
    hits_.push_back({Action::Blocked, 0, box, {}});
    draw_label_in(canvas, folders ? "Open folder" : "Open file", {box.x + padding, box.y + px(4), width, px(40)}, Face::Bold, px(15), theme()[Role::Text]);
    icon_button(canvas, {box.x + width - px(40), box.y + px(10), px(26), px(26)}, {.icon = Icon::Cross, .action = Action::ClosePicker});

    const Rect input{box.x + padding, box.y + px(44), width - 2 * padding, px(32)};
    canvas.fill_round({input.x - 1, input.y - 1, input.w + 2, input.h + 2}, px(7), theme()[Role::Accent]);
    canvas.fill_round(input, px(6), theme()[Role::Surface]);
    draw_field(canvas, Field::Picker, {input.x + px(10), input.y, input.w - px(20), input.h}, "Type a name, or a path starting with / or ~");
    icon_button(canvas, {input.x, box.y + px(83), px(26), px(26)}, {.icon = Icon::ArrowUp, .action = Action::PickerUp, .tip = "Up  Backspace", .enabled = !is_root(picker_.directory())});
    draw_label_in(canvas, picker_.directory(), {input.x + px(32), box.y + px(83), input.w - px(32), px(26)}, Face::Mono, size - px(1), theme()[Role::Secondary]);

    const Rect list{box.x + px(8), box.y + px(114), width - px(16), list_height};
    const auto &entries = picker_.entries();
    picker_scroll_ = std::clamp(picker_scroll_, 0.0f, std::max(0.0f, (float)entries.size() * row - list.h));
    canvas.set_clip(list);
    if (entries.empty()) draw_label_in(canvas, folders ? "No folders" : "No folders or documents", {list.x + px(10), list.y, list.w, row}, Face::Italic, size, theme()[Role::Muted]);
    for (size_t i = (size_t)(picker_scroll_ / row); i < entries.size(); i++) {
        const Rect r{list.x, list.y + (float)i * row - picker_scroll_, list.w, row};
        if (r.y > list.y + list.h) break;
        const float top = std::max(r.y, list.y);
        const Rect visible{r.x, top, r.w, std::min(r.y + r.h, list.y + list.h) - top};
        if (i == picker_.selected() || hovered(visible)) canvas.fill_round(r, px(5), theme()[i == picker_.selected() ? Role::Active : Role::Hover]);
        draw_icon(canvas, entries[i].directory ? Icon::Folder : Icon::File, {r.x + px(8), r.y, px(15), r.h}, px(15), theme()[Role::Secondary]);
        draw_label_in(canvas, entries[i].name, {r.x + px(32), r.y, r.w - px(40), r.h}, Face::Sans, size, theme()[Role::Text]);
        if (visible.h > 0) hits_.push_back({Action::PickerEntry, (uint32_t)i, visible, {}});
    }
    canvas.reset_clip();
    if (!folders) return;
    const float y = box.y + height - px(42);
    const float next = text_button(canvas, "Open this folder", box.x + padding, y, px(30), {.action = Action::PickerAccept}, true);
    text_button(canvas, "Cancel", next + px(8), y, px(30), {.action = Action::ClosePicker}, false);
}

void App::draw_menu(Canvas &canvas) {
    const float row = px(28), gap = px(9), size = px(kUiTextSize), padding = px(5);
    const float formats = menu_formats_ ? px(34) + gap : 0;
    float width = px(menu_formats_ ? 210 : 150), height = 2 * padding + formats;
    for (const MenuItem &item : menu_) {
        width = std::max(width, std::min(px(320), label_width(item.label, Face::Sans, size) + px(34) + (item.shortcut.empty() ? 0 : label_width(shortcut_label(item.shortcut), Face::Sans, size) + px(24))));
        height += row + (item.separated ? gap : 0);
    }
    const Rect box{std::round(std::clamp(menu_x_, px(4), std::max(px(4), (float)width_ - width - px(4)))), std::round(std::clamp(menu_y_, px(4), std::max(px(4), (float)height_ - height - px(4)))), std::ceil(width), height};
    cover(Action::CloseMenu);
    draw_popup(canvas, box, px(8));
    hits_.push_back({Action::Blocked, 0, box, {}});
    float y = box.y + padding + formats;
    if (menu_formats_) {
        draw_menu_formats(canvas, {box.x + padding, box.y + padding, box.w - 2 * padding, formats - gap});
        canvas.fill({box.x, std::round(y - gap / 2), box.w, 1}, theme()[Role::Border]);
    }
    for (uint32_t i = 0; i < menu_.size(); i++) {
        const MenuItem &item = menu_[i];
        if (item.separated) {
            canvas.fill({box.x, std::round(y + gap / 2), box.w, 1}, theme()[Role::Border]);
            y += gap;
        }
        const Rect r{box.x + padding, y, box.w - 2 * padding, row};
        if (item.enabled && hovered(r)) canvas.fill_round(r, px(5), theme()[Role::Hover]);
        const Color color = theme()[item.danger ? Role::Danger : Role::Text];
        draw_label_in(canvas, item.label, {r.x + px(10), r.y, r.w - px(12), r.h}, Face::Sans, size, item.enabled ? color : with_alpha(color, 0.4f));
        if (const float w = item.shortcut.empty() ? 0 : label_width(shortcut_label(item.shortcut), Face::Sans, size); w > 0)
            draw_label_in(canvas, shortcut_label(item.shortcut), {r.x + r.w - w - px(10), r.y, w + 1, r.h}, Face::Sans, size, with_alpha(theme()[Role::Muted], item.enabled ? 1 : 0.4f));
        if (item.enabled) hits_.push_back({Action::MenuItem, i, r, {}});
        y += row;
    }
}

// What the whole selection has already is lit; a click takes it away.
void App::draw_menu_formats(Canvas &canvas, const Rect &row) {
    struct Format { Command command; std::string_view label, tip; Face face = Face::Sans; uint16_t style = 0; };
    static constexpr Format kFormats[] = {
        {Command::Bold, "B", "Bold  Ctrl+Shift+B", Face::Bold, kBold}, {Command::Italic, "I", "Italic  Ctrl+Shift+I", Face::Italic, kItalic}, {Command::Strike, "S", "Strikethrough  Ctrl+Shift+X", Face::Sans, kStrike},
        {Command::Code, "<>", "Code  Ctrl+Shift+K", Face::Mono, kCode}, {Command::Link, "", "Link  Ctrl+K"}};
    const TextRange selection = text().selection();
    const uint16_t styles = common_style(text().doc, selection);
    const bool linkable = can_link(text().doc, selection), linked = linkable && link_in(text().doc, text().source(), selection);
    const float width = row.w / (float)std::size(kFormats), size = px(kUiTextSize + 1);
    float x = row.x;
    for (const Format &f : kFormats) {
        const Rect r{std::round(x + px(1)), row.y, std::floor(width - px(2)), row.h};
        x += width;
        const bool active = f.style ? (styles & f.style) != 0 : linked, enabled = f.style || linkable;
        if (active || (enabled && hovered(r))) canvas.fill_round(r, px(5), theme()[active ? Role::Active : Role::Hover]);
        const Color color = with_alpha(theme()[active ? Role::Accent : Role::Text], enabled ? 1 : 0.35f);
        const float text_width = label_width(f.label, f.face, size), left = r.x + (r.w - text_width) / 2;
        if (f.command == Command::Link) draw_icon(canvas, Icon::Link, r, px(14), color);
        else draw_label_in(canvas, f.label, {left, r.y, r.w, r.h}, f.face, size, color);
        if (f.command == Command::Strike) canvas.fill({std::round(left - px(1.5f)), std::round(r.y + r.h / 2), std::round(text_width + px(3)), std::max(1.0f, std::round(px(1)))}, color);
        if (enabled) hits_.push_back({Action::Command, (uint32_t)f.command, r, f.tip});
    }
}

void App::draw_commit(Canvas &canvas) {
    const float width = std::min(px(430), (float)width_ - px(20)), height = px(146), padding = px(20);
    const Rect box{std::round(((float)width_ - width) / 2), std::round(((float)height_ - height) / 2), width, height}, input{box.x + padding, box.y + px(50), width - 2 * padding, px(32)};
    cover(Action::CancelField);
    canvas.fill({0, 0, (float)width_, (float)height_}, kDim);
    draw_popup(canvas, box, px(10));
    hits_.push_back({Action::Blocked, 0, box, {}});
    const std::string verb = commit_pushes_ ? "Commit and push" : "Commit";
    draw_label(canvas, verb + " " + tab_title(*tabs_.current()), box.x + padding, box.y + px(32), width - 2 * padding, Face::Bold, px(15), theme()[Role::Text]);
    canvas.fill_round({input.x - 1, input.y - 1, input.w + 2, input.h + 2}, px(7), theme()[Role::Accent]);
    canvas.fill_round(input, px(6), theme()[Role::Surface]);
    draw_field(canvas, Field::Commit, {input.x + px(10), input.y, input.w - px(20), input.h}, "Describe the change");
    const float y = box.y + height - px(46), next = text_button(canvas, verb, box.x + px(16), y, px(30), {.action = Action::Commit}, true);
    text_button(canvas, "Cancel", next + px(8), y, px(30), {.action = Action::CancelField}, false);
}
