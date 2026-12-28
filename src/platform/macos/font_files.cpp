// See font_files.h.
#include "../font_files.h"

#include <cstdlib>

namespace {

constexpr int kEmojiForText = 0; // the other font in the collection is for the interface

std::vector<std::string> font_directories() {
    std::vector<std::string> directories{"/System/Library/Fonts", "/Library/Fonts"};
    if (const char *home = getenv("HOME")) directories.push_back(std::string(home) + "/Library/Fonts");
    return directories;
}

} // namespace

// The interface font, San Francisco, is a variable font, which stb_truetype can only show in one weight.
const SystemFonts &system_fonts() {
    static const SystemFonts fonts{
        .directories = font_directories(),
        .sans = {{{"HelveticaNeue.ttc"}, {"Helvetica.ttc"}, {"Arial.ttf"}},
                 {{"HelveticaNeue.ttc"}, {"Helvetica.ttc"}, {"Arial Bold.ttf"}},
                 {{"HelveticaNeue.ttc"}, {"Helvetica.ttc"}, {"Arial Italic.ttf"}},
                 {{"HelveticaNeue.ttc"}, {"Helvetica.ttc"}, {"Arial Bold Italic.ttf"}}},
        .mono = {{{"Menlo.ttc"}, {"Courier New.ttf"}},
                 {{"Menlo.ttc"}, {"Courier New Bold.ttf"}}},
        .serif = {{{"Georgia.ttf"}, {"Times New Roman.ttf"}},
                  {{"Georgia Bold.ttf"}, {"Times New Roman Bold.ttf"}},
                  {{"Georgia Italic.ttf"}, {"Times New Roman Italic.ttf"}},
                  {{"Georgia Bold Italic.ttf"}, {"Times New Roman Bold Italic.ttf"}}},
        .fallback = {{"Hiragino Sans GB.ttc"}, {"AppleSDGothicNeo.ttc"}, {"Arial Unicode.ttf"}, {"Apple Symbols.ttf"}, {"STIXTwoMath.otf"}},
        .fallback_bold = {{"Hiragino Sans GB.ttc"}, {"AppleSDGothicNeo.ttc"}},
        .emoji = {{"Apple Color Emoji.ttc", kEmojiForText}},
        .advice = "Helvetica and Arial are both missing"};
    return fonts;
}
