// See text_field.h.
#include "text_field.h"
#include "text.h"

#include <algorithm>
#include <utility>

namespace {

constexpr size_t kMaxUndo = 100;

} // namespace

void TextField::set(std::string value) {
    text = std::move(value);
    caret = anchor = text.size();
    undo_.clear();
    redo_.clear();
    typing_ = false;
}

void TextField::remember(bool typing) {
    redo_.clear();
    if (!std::exchange(typing_, typing) || !typing || caret != anchor) undo_.push_back({text, caret, anchor});
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
}

bool TextField::step_history(std::vector<State> &from, std::vector<State> &to) {
    typing_ = false;
    if (from.empty()) return false;
    to.push_back({std::move(text), caret, anchor});
    State state = std::move(from.back());
    from.pop_back();
    text = std::move(state.text);
    caret = state.caret;
    anchor = state.anchor;
    return true;
}

void TextField::select(size_t begin, size_t end) {
    anchor = std::min(begin, text.size());
    caret = std::min(end, text.size());
    typing_ = false;
}

void TextField::insert(std::string_view typed) {
    typed = typed.substr(0, typed.find('\n'));
    const size_t begin = std::min(caret, anchor), end = std::max(caret, anchor);
    if (begin == end && typed.empty()) return;
    remember(typed.size() == decode_utf8(typed, 0).length);
    text.replace(begin, end - begin, typed);
    caret = anchor = begin + typed.size();
}

std::string_view TextField::selected() const {
    const size_t begin = std::min(caret, anchor);
    return std::string_view(text).substr(begin, std::max(caret, anchor) - begin);
}

TextField::Result TextField::key(char32_t key, const Modifiers &mods) {
    const auto move = [&](size_t to) { caret = to; if (!mods.shift) anchor = to; typing_ = false; return Result::Moved; };
    const auto beside = [&](bool forward) { return mods.ctrl ? next_word_edge(text, caret, forward) : forward ? next_cluster(text, caret) : previous_cluster(text, caret); };
    const auto erase = [&](bool forward) {
        if (caret != anchor) { insert(""); return Result::Changed; }
        const size_t from = caret, to = beside(forward);
        if (from == to) return Result::Moved;
        remember(false);
        text.erase(std::min(from, to), std::max(from, to) - std::min(from, to));
        caret = anchor = std::min(from, to);
        return Result::Changed;
    };
    const bool collapses = caret != anchor && !mods.shift && !mods.ctrl;
    switch (key) {
        case kKeyLeft: return move(collapses ? std::min(caret, anchor) : beside(false));
        case kKeyRight: return move(collapses ? std::max(caret, anchor) : beside(true));
        case kKeyUp:
        case kKeyHome: return move(0);
        case kKeyDown:
        case kKeyEnd: return move(text.size());
        case kKeyBackspace: return erase(false);
        case kKeyDelete: return erase(true);
        default: break;
    }
    const char32_t letter = mods.ctrl && key < kKeyEscape ? key | 0x20 : 0;
    if (letter == 'a') { select(0, text.size()); return Result::Moved; }
    if (letter == 'z' || letter == 'y') return (letter == 'z' && !mods.shift ? step_history(undo_, redo_) : step_history(redo_, undo_)) ? Result::Changed : Result::Moved;
    if (mods.ctrl || mods.alt || mods.super || key < ' ' || key >= kKeyEscape) return Result::Ignored;
    std::string typed;
    append_utf8(typed, key);
    insert(typed);
    return Result::Changed;
}
