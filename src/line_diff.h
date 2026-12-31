// Compares two versions of a text line by line, and takes single changes back.
#pragma once
#include "source_edit.h"
#include "source_patch.h"

#include <cstdint>
#include <string_view>
#include <vector>

// The pieces between line breaks, so there is always at least one line and the last one may be empty.
class Lines {
public:
    explicit Lines(std::string_view text);
    uint32_t size() const { return (uint32_t)starts_.size(); }
    size_t begin_of(uint32_t line) const { return line < size() ? starts_[line] : text_.size(); }
    size_t end_of(uint32_t line) const { return line + 1 < size() ? starts_[line + 1] - 1 : text_.size(); } // before the line break
    std::string_view operator[](uint32_t line) const { return text_.substr(begin_of(line), end_of(line) - begin_of(line)); }
    std::string_view slice(uint32_t begin, uint32_t end) const { return begin == end ? std::string_view{} : text_.substr(begin_of(begin), end_of(end - 1) - begin_of(begin)); }

private:
    std::string_view text_;
    std::vector<uint32_t> starts_;
};

struct LineRange { uint32_t begin = 0, end = 0; bool empty() const { return begin == end; } uint32_t size() const { return end - begin; } };
struct LineChange { LineRange before, after; }; // one of them may be empty, but still tells the place

std::vector<LineChange> changed_lines(const Lines &before, const Lines &after); // ascending, with equal lines between them
Patch restoring_patch(const Lines &before, const Lines &after, const LineChange &change); // for the text of `after`

struct ChangedPart { TextRange before, after; };
ChangedPart changed_part(std::string_view before, std::string_view after); // what is left without the common beginning and end
