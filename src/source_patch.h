// Replacing parts of a Markdown source, for the modules that hold the editing rules.
#pragma once
#include "document.h"

#include <string>
#include <string_view>
#include <vector>

struct Patch { size_t begin = 0, end = 0; std::string text; }; // ascending and non-overlapping within one list
using Patches = std::vector<Patch>;

inline std::string apply(std::string_view source, const Patches &patches) {
    std::string out;
    out.reserve(source.size() + 64);
    size_t at = 0;
    for (const Patch &p : patches) {
        out += source.substr(at, p.begin - at);
        out += p.text;
        at = p.end;
    }
    return out += source.substr(at);
}

inline bool holds_structure(const Block &b) { return b.kind == BlockKind::Table || b.kind == BlockKind::Code || b.html; }
inline bool can_merge(const Block &b) { return (b.kind == BlockKind::Paragraph || b.kind == BlockKind::Heading) && !b.html; }
