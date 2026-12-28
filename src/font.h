// System font discovery, per-character fallback, metrics and a bounded glyph cache.
#pragma once
#include "canvas.h"
#include "math_tables.h"
#include "picture_glyphs.h"
#include "text.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct stbtt_fontinfo;
struct FontFile;

enum class Face : uint8_t { Sans, Bold, Italic, BoldItalic, Mono, MonoBold, Serif, SerifBold, SerifItalic, SerifBoldItalic, Math, Count = Math + (int)MathFont::Count }; // from Math on, in the order of MathFont
enum class Typeface : uint8_t { Sans, Serif, Mono, Count }; // what a document is set in

constexpr Face math_face(MathFont font) { return (Face)((int)Face::Math + (int)font); }

struct Glyph {
    Mask mask;
    std::span<const uint32_t> picture; // instead of the mask's coverage, for characters with colours of their own
    int offset_x = 0, offset_y = 0; // from the pen position on the baseline

    void draw(Canvas &canvas, int x, int baseline, Color color) const;
};

struct GlyphOutline { // in units of the text size, y grows upwards
    struct Step { enum Kind : uint8_t { Move, Line, Curve } kind = Move; float x = 0, y = 0, ax = 0, ay = 0, bx = 0, by = 0; }; // a, b: control points
    std::vector<Step> steps;
    float advance = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

class Fonts {
public:
    Fonts();
    ~Fonts();
    bool load(std::string &error);
    void load_serif(); // on demand, to save memory for those who never use it
    void load_math();

    // Like decode_utf8, but an emoji made of several characters counts as one, with a `cp` that only these functions understand.
    Decoded next_char(std::string_view text, size_t at) const;
    static bool is_sequence(char32_t cp) { return cp >= kSequence; } // whether it is such an emoji

    // Advance of `cp` in pixels, including kerning against `previous` (0 = none).
    float advance(Face face, float size, char32_t cp, char32_t previous = 0);
    const Glyph &glyph(Face face, float size, char32_t cp, float x_fraction);
    uint32_t glyph_id(Face face, char32_t cp); // the same shape has the same one
    const GlyphOutline &outline(uint32_t glyph_id);
    bool has_pictures(uint32_t glyph_id) const; // whether its font consists of pictures
    PictureGlyph picture(uint32_t glyph_id, float size) const; // without a PNG for ordinary characters
    void forget_outlines() { outlines_.clear(); }
    float baseline(Face face, float size, float line_height) const; // centers the font in a line box

private:
    struct File;
    using FileIndex = std::unordered_map<std::string, std::string>; // file name -> path
    struct Resolved { uint8_t file; uint16_t glyph; uint16_t advance; };
    static constexpr char32_t kSequence = 1u << 22; // above all characters; the lower bits are the glyph in the emoji font
    static constexpr size_t kAscii = 128, kFaces = (size_t)Face::Count;

    int open_file(const FontFile &font, Face face); // index in files_, -1 if missing
    bool load_face(size_t face);
    Resolved resolve(Face face, char32_t cp);
    Resolved find(Face face, char32_t cp) const;
    Resolved resolved_glyph(uint8_t file, int glyph) const;
    void load_emoji();
    Glyph draw_picture(const PictureGlyph &picture, float size);
    int kerning(Face face, char32_t left, char32_t right);

    FileIndex index_;
    std::unordered_map<std::string, uint8_t> opened_;
    bool serif_loaded_ = false, math_loaded_ = false;
    std::vector<std::unique_ptr<File>> files_;
    std::array<uint8_t, kFaces> primary_{};
    std::vector<uint8_t> fallback_, fallback_bold_;
    std::optional<uint8_t> emoji_; // in files_
    std::array<std::array<Resolved, kAscii>, kFaces> ascii_{};
    std::unordered_map<uint32_t, Resolved> resolved_;
    std::array<std::vector<int16_t>, kFaces> kerning_; // ASCII pairs, filled on demand
    std::unordered_map<uint64_t, Glyph> glyphs_;
    std::unordered_map<uint32_t, GlyphOutline> outlines_; // only while printing
    std::vector<std::unique_ptr<uint8_t[]>> glyph_blocks_;
    size_t glyph_block_used_ = 0;
    uint8_t *allocate_pixels(size_t bytes); // aligned for 32-bit pixels
};
