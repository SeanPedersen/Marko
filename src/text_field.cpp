// See text_field.h.
#include "text_field.h"
#include "text.h"

#include <algorithm>
#include <utility>

void TextField::set(std::string value) {
    text = std::move(value);
    caret = anchor = text.size();
}

void TextField::select(size_t begin, size_t end) {
    anchor = std::min(begin, text.size());
    caret = std::min(end, text.size());
}

void TextField::insert(std::string_view typed) {
    typed = typed.substr(0, typed.find('\n'));
    const size_t begin = std::min(caret, anchor), end = std::max(caret, anchor);
    text.replace(begin, end - begin, typed);
    caret = anchor = begin + typed.size();
}

std::string_view TextField::selected() const {
    const size_t begin = std::min(caret, anchor);
    return std::string_view(text).substr(begin, std::max(caret, anchor) - begin);
}

TextField::Result TextField::key(char32_t key, const Modifiers &mods) {
    const auto move = [&](size_t to) { caret = to; if (!mods.shift) anchor = to; return Result::Moved; };
    const auto erase = [&](size_t to) { if (caret == anchor) caret = to; insert(""); return Result::Changed; };
    const auto word_start = [&] {
        size_t at = caret;
        while (at > 0 && text[at - 1] == ' ') at--;
        while (at > 0 && text[at - 1] != ' ' && text[at - 1] != '/') at--;
        return at == caret ? previous_cluster(text, caret) : at;
    };
    switch (key) {
        case kKeyLeft: return move(caret != anchor && !mods.shift ? std::min(caret, anchor) : mods.ctrl ? word_start() : previous_cluster(text, caret));
        case kKeyRight: return move(caret != anchor && !mods.shift ? std::max(caret, anchor) : next_cluster(text, caret));
        case kKeyHome: return move(0);
        case kKeyEnd: return move(text.size());
        case kKeyBackspace: return erase(caret == 0 ? 0 : mods.ctrl ? word_start() : previous_cluster(text, caret));
        case kKeyDelete: return erase(next_cluster(text, caret));
        default: break;
    }
    if (mods.ctrl && (key | 0x20) == 'a') { select(0, text.size()); return Result::Moved; }
    if (mods.ctrl || mods.alt || mods.super || key < ' ' || key >= kKeyEscape) return Result::Ignored;
    std::string typed;
    append_utf8(typed, key);
    insert(typed);
    return Result::Changed;
}
