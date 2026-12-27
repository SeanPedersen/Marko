// A single line of editable text, such as the find bar or a file name.
#pragma once
#include "keys.h"

#include <cstddef>
#include <string>
#include <string_view>

struct TextField {
    std::string text;
    size_t caret = 0, anchor = 0; // bytes; the selection lies between them
    float scroll = 0;             // pixels that text too long for its place is moved to the left

    void set(std::string value);              // caret at the end
    void select(size_t begin, size_t end);
    void insert(std::string_view typed);      // replaces the selection; stops at a line end
    std::string_view selected() const;

    enum class Result { Ignored, Moved, Changed };
    Result key(char32_t key, const Modifiers &mods); // editing keys only; Return, Escape and Tab belong to the owner
};
