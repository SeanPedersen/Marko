// See math_fonts.h.
#include "math_fonts.h"

#include <iterator>

namespace {

constexpr unsigned char kMain[] = {
#embed "../third_party/katex/fonts/KaTeX_Main-Regular.ttf"
};
constexpr unsigned char kMainBold[] = {
#embed "../third_party/katex/fonts/KaTeX_Main-Bold.ttf"
};
constexpr unsigned char kItalic[] = {
#embed "../third_party/katex/fonts/KaTeX_Math-Italic.ttf"
};
constexpr unsigned char kAms[] = {
#embed "../third_party/katex/fonts/KaTeX_AMS-Regular.ttf"
};
constexpr unsigned char kCalligraphic[] = {
#embed "../third_party/katex/fonts/KaTeX_Caligraphic-Regular.ttf"
};
constexpr unsigned char kSize1[] = {
#embed "../third_party/katex/fonts/KaTeX_Size1-Regular.ttf"
};
constexpr unsigned char kSize2[] = {
#embed "../third_party/katex/fonts/KaTeX_Size2-Regular.ttf"
};
constexpr unsigned char kSize3[] = {
#embed "../third_party/katex/fonts/KaTeX_Size3-Regular.ttf"
};
constexpr unsigned char kSize4[] = {
#embed "../third_party/katex/fonts/KaTeX_Size4-Regular.ttf"
};
constexpr unsigned char kTextItalic[] = {
#embed "../third_party/katex/fonts/KaTeX_Main-Italic.ttf"
};
constexpr unsigned char kSansSerif[] = {
#embed "../third_party/katex/fonts/KaTeX_SansSerif-Regular.ttf"
};
constexpr unsigned char kTypewriter[] = {
#embed "../third_party/katex/fonts/KaTeX_Typewriter-Regular.ttf"
};
constexpr unsigned char kScript[] = {
#embed "../third_party/katex/fonts/KaTeX_Script-Regular.ttf"
};
constexpr unsigned char kFraktur[] = {
#embed "../third_party/katex/fonts/KaTeX_Fraktur-Regular.ttf"
};
constexpr unsigned char kBoldItalic[] = {
#embed "../third_party/katex/fonts/KaTeX_Math-BoldItalic.ttf"
};

constexpr std::span<const unsigned char> kFiles[] = {kMain, kMainBold, kItalic, kAms, kCalligraphic, kSize1, kSize2, kSize3, kSize4, kTextItalic, kSansSerif, kTypewriter, kScript, kFraktur, kBoldItalic}; // in the order of MathFont
static_assert(std::size(kFiles) == (size_t)MathFont::Count);

} // namespace

std::span<const unsigned char> math_font_file(MathFont font) { return kFiles[(size_t)font]; }
