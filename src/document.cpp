// Chooses the parser: Markdown is delegated to markdown.cpp, other formats become one block per source line.
#include "document.h"
#include "highlight.h"
#include "paths.h"

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace {

void parse_source_lines(std::string source, std::string_view language, bool prose, bool editable, Document &out) {
    out.text = std::move(source);
    const auto size = (uint32_t)out.text.size();
    out.plain = true;
    for (uint32_t begin = 0; begin < size || (editable && begin == size);) { // the empty last line can hold the caret
        const auto end = (uint32_t)std::min<size_t>(out.text.find('\n', begin), size);
        Block line{.kind = BlockKind::SourceLine, .tight = true, .first = (uint32_t)out.spans.size(), .text_begin = begin, .text_end = end};
        if (prose || begin == end) out.spans.push_back({begin, end, (uint16_t)(prose ? 0 : kCode)});
        else highlight_code(out, begin, end, language);
        line.last = (uint32_t)out.spans.size();
        out.blocks.push_back(line);
        begin = end + 1;
    }
}

} // namespace

std::string Document::block_text(const Block &block) const {
    std::string out;
    for (uint32_t i = block.first; i < block.last; i++) if (spans[i].image == kNoImage) out += spans[i].formula != kNoFormula ? std::string_view(formulas[spans[i].formula].source) : slice(spans[i].begin, spans[i].end);
    if (block.first < block.last && spans[block.first].image != kNoImage) out.erase(0, out.find_first_not_of(' '));
    return out;
}

Document parse_document(const std::string &path, std::string source, const ParseOptions &options) {
    Document out;
    std::string extension = fs::path(path).extension().generic_string();
    std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return (char)tolower(c); });
    if (is_markdown(path)) parse_markdown(source, fs::path(path).parent_path().generic_string(), options, out);
    else if (extension.empty() || extension == ".txt" || extension == ".log") parse_source_lines(std::move(source), "", true, options.editable, out);
    else parse_source_lines(std::move(source), std::string_view(extension).substr(1), false, options.editable, out);
    out.text.shrink_to_fit();
    out.spans.shrink_to_fit();
    out.blocks.shrink_to_fit();
    return out;
}
