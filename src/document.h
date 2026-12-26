// A parsed file: one text buffer plus flat arrays of styled spans and blocks that index into it.
#pragma once
#include "math.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

enum Style : uint16_t { kBold = 1, kItalic = 2, kCode = 4, kStrike = 8, kMuted = 16, kString = 32, kNumber = 64, kKeyword = 128 };

constexpr uint16_t kNoLink = 0xFFFF, kNoImage = 0xFFFF, kNoFormula = 0xFFFF;
constexpr std::string_view kImageCharacter = "\uFFFC"; // stands in the text for a picture or formula between words
constexpr std::string_view kWikiScheme = "wiki:"; // starts the address of [[links]]

struct Span { uint32_t begin = 0, end = 0; uint16_t style = 0, link = kNoLink, image = kNoImage, formula = kNoFormula; bool is_text() const { return image == kNoImage && formula == kNoFormula; } };

enum class Align : uint8_t { Left, Center, Right };

struct Cell { uint32_t first_span = 0, last_span = 0; Align align = Align::Left; bool header = false; };

enum class BlockKind : uint8_t { Paragraph, Heading, Code, Rule, Table, Image, SourceLine };
enum class Task : uint8_t { None, Open, Done };

struct Block {
    BlockKind kind = BlockKind::Paragraph;
    uint8_t level = 0;       // heading level
    uint8_t list_depth = 0, quote_depth = 0;
    Task task = Task::None;
    bool html = false;       // came from raw HTML
    bool tight = false;      // follows its predecessor closely, as in compact lists
    uint32_t first = 0, last = 0; // spans; cells for Table; `first` is the image index for Image
    uint32_t marker_begin = 0, marker_end = 0; // list marker inside the text
    uint32_t text_begin = 0, text_end = 0;     // without the marker
    uint32_t columns = 0;    // Table only
};

// Links rendered text to the file it came from. Lengths differ where one is not a copy of the other, e.g. "&amp;".
struct SourceSegment {
    uint32_t text = 0, source = 0, length = 0, source_length = 0;
    bool stand_in = false; // for a formula or picture, which may by chance be written with as many bytes
    bool verbatim() const { return length == source_length && !stand_in; }
};

// The formula that is shown as it is written, because the caret is in it.
struct OpenFormula {
    uint32_t text_begin = 0, text_end = 0;
    size_t begin = 0, end = 0; // in the source, with the dollar signs; both 0: none
    bool display = false;
    bool touches(size_t source) const { return end > 0 && source >= begin && source <= end; }
    bool overlaps(uint32_t from, uint32_t to) const { return end > 0 && from < text_end && to > text_begin; }
};

struct ImageRef { std::string path; int width = 0, height = 0; };

struct Document {
    std::string text;
    std::vector<Span> spans;
    std::vector<Cell> cells;
    std::vector<Block> blocks;
    std::vector<ImageRef> images;
    std::vector<Formula> formulas;
    std::vector<std::string> links;
    std::vector<SourceSegment> map; // ascending; only filled for editing
    OpenFormula open_formula;
    bool plain = false;             // the text is the source, byte for byte

    std::string_view slice(uint32_t begin, uint32_t end) const { return std::string_view(text).substr(begin, end - begin); }
    std::string block_text(const Block &block) const; // plain text of a span-based block, formulas as they are written, without pictures
};

constexpr size_t kNoCaret = SIZE_MAX;

struct ParseOptions {
    bool editable = false;    // record Document::map
    size_t caret = kNoCaret;  // keeps blank paragraphs and trailing spaces at the caret visible
    size_t open_formula = kNoCaret; // a place in the source; the formula that touches it is not set but shown as it is written
};

Document parse_document(const std::string &path, std::string source, const ParseOptions &options = {}); // the path selects the format
void parse_markdown(std::string_view source, const std::string &base_dir, const ParseOptions &options, Document &out);
std::string anchor_slug(std::string_view heading);
