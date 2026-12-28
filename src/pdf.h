// Writes PDF files with text, filled shapes, pictures and web links. Coordinates are points from the top left corner of a page.
// Letters are embedded as outlines, only those that are used, so any font works and the text can still be searched and copied.
#pragma once
#include "font.h"
#include "images.h"

#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Pdf {
public:
    Pdf(Fonts &fonts, float width, float height) : fonts_(fonts), width_(width), height_(height) {}

    void new_page();
    void fill(const Rect &area, float radius, Color color);
    void line(float x0, float y0, float x1, float y1, float thickness, Color color);
    void link(const Rect &area, std::string_view address);
    void image(const std::string &path, const Rect &area);

    // Letters are placed one by one, as kerning and tabs require it; those of one piece must share a line.
    void begin_text(Face face, float size, Color color, float x, float baseline);
    void letter(char32_t cp, float x, std::string_view source = {}); // `source`: the characters of an emoji made of several, for copying
    void end_text();

    std::string finish(std::string_view title);

private:
    struct Letter { uint32_t glyph = 0; std::string text; }; // UTF-8
    struct PlacedGlyph { uint32_t glyph = 0; float x = 0; };
    struct Page { std::string content, links; };

    size_t add(std::string object); // returns its number
    size_t add_stream(std::string_view entries, std::string_view data, bool compress = true);
    size_t reserve() { objects_.emplace_back(); return objects_.size(); }
    size_t add_bitmap(const Bitmap &bitmap);
    size_t add_image(const std::string &path, const Rect &area);
    size_t add_font(size_t first_letter);
    void place_picture(size_t object, const Rect &area);
    void set_color(Color color);
    void select_font(size_t font);

    Fonts &fonts_;
    ImageCache images_;
    float width_, height_;
    std::vector<std::string> objects_; // object 1 is the first
    std::vector<Page> pages_;
    std::vector<Letter> letters_; // each group of 256 is one font
    std::unordered_map<uint64_t, uint32_t> letter_index_;
    std::map<std::string, size_t> pictures_; // path and size -> object

    Face face_ = Face::Sans;
    std::vector<PlacedGlyph> picture_glyphs_; // of the current piece of text, drawn after it
    float baseline_ = 0, size_ = 0, pen_ = 0; // of the current piece of text; `pen_` is where a viewer would go on
    size_t font_ = 0;
    bool in_array_ = false, in_string_ = false;
};
