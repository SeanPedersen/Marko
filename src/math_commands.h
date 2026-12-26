// The commands that the parser of LaTeX math knows, apart from plain symbols and macros. Only included by math_parse.cpp.
#pragma once
#include "math_parse.h"

#include <algorithm>
#include <iterator>
#include <string_view>
#include <utility>

template <typename T> using Named = std::pair<std::string_view, T>;

template <typename T, size_t N> const T *lookup(const Named<T> (&table)[N], std::string_view name) {
    const auto found = std::ranges::find(table, name, &Named<T>::first);
    return found == std::end(table) ? nullptr : &found->second;
}

inline constexpr std::string_view kNames[] = {"\\arccos", "\\arcsin", "\\arctan", "\\arg", "\\cos", "\\cosec", "\\cosh", "\\cot", "\\coth", "\\csc", "\\deg", "\\dim", "\\exp", "\\hom", "\\ker", "\\lg", "\\ln", "\\log", "\\sec", "\\sin", "\\sinh", "\\tan", "\\tanh"};
inline constexpr std::string_view kNamesWithLimits[] = {"\\det", "\\gcd", "\\inf", "\\lim", "\\max", "\\min", "\\Pr", "\\sup"};
inline constexpr std::string_view kIntegrals[] = {"\\int", "\\iint", "\\iiint", "\\oint", "∫", "∬", "∭", "∮"}; // big, but their limits stay at the side

inline constexpr Named<MathLength> kSpaces[] = {
    {"\\,", {MathLength::Mu, 3}}, {"\\thinspace", {MathLength::Mu, 3}}, {"\\:", {MathLength::Mu, 4}}, {"\\>", {MathLength::Mu, 4}}, {"\\medspace", {MathLength::Mu, 4}}, {"\\;", {MathLength::Mu, 5}}, {"\\thickspace", {MathLength::Mu, 5}}, {"\\!", {MathLength::Mu, -3}}, {"\\negthinspace", {MathLength::Mu, -3}}, {"\\negmedspace", {MathLength::Mu, -4}}, {"\\negthickspace", {MathLength::Mu, -5}},
    {"\\@one", {MathLength::Mu, 1}}, {"\\@back", {MathLength::Mu, -10}}, {"\\enspace", {MathLength::Em, 0.5f}}, {"\\quad", {MathLength::Em, 1}}, {"\\qquad", {MathLength::Em, 2}}};

inline constexpr Named<MathStyle> kStyles[] = {{"\\displaystyle", MathStyle::Display}, {"\\textstyle", MathStyle::Text}, {"\\scriptstyle", MathStyle::Script}, {"\\scriptscriptstyle", MathStyle::ScriptScript}};

inline constexpr Named<MathClass> kClasses[] = {{"\\mathord", MathClass::Ord}, {"\\mathop", MathClass::Op}, {"\\mathbin", MathClass::Bin}, {"\\mathrel", MathClass::Rel}, {"\\mathopen", MathClass::Open}, {"\\mathclose", MathClass::Close}, {"\\mathpunct", MathClass::Punct}, {"\\mathinner", MathClass::Inner}};

struct FractionKind { bool bar = true; char16_t left = 0, right = 0; bool own_style = false; MathStyle style = MathStyle::Display; bool continued = false; };
inline constexpr Named<FractionKind> kFractions[] = {
    {"\\frac", {}}, {"\\cfrac", {.own_style = true, .continued = true}}, {"\\dfrac", {.own_style = true}}, {"\\tfrac", {.own_style = true, .style = MathStyle::Text}},
    {"\\binom", {.bar = false, .left = '(', .right = ')'}}, {"\\dbinom", {.bar = false, .left = '(', .right = ')', .own_style = true}}, {"\\tbinom", {.bar = false, .left = '(', .right = ')', .own_style = true, .style = MathStyle::Text}}};

inline constexpr Named<MathFont> kAlphabets[] = {{"\\mathrm", MathFont::Main}, {"\\mathbf", MathFont::MainBold}, {"\\bold", MathFont::MainBold}, {"\\mathnormal", MathFont::Italic}, {"\\mathcal", MathFont::Calligraphic}, {"\\mathbb", MathFont::Ams}, {"\\Bbb", MathFont::Ams},
    {"\\mathit", MathFont::TextItalic}, {"\\mathsf", MathFont::SansSerif}, {"\\mathtt", MathFont::Typewriter}, {"\\mathscr", MathFont::Script}, {"\\mathfrak", MathFont::Fraktur}, {"\\frak", MathFont::Fraktur}, {"\\boldsymbol", MathFont::BoldItalic}, {"\\bm", MathFont::BoldItalic}};
inline constexpr Named<MathFont> kTexts[] = {{"\\text", MathFont::Main}, {"\\textrm", MathFont::Main}, {"\\textnormal", MathFont::Main}, {"\\mbox", MathFont::Main}, {"\\textbf", MathFont::MainBold}, {"\\textit", MathFont::TextItalic}, {"\\emph", MathFont::TextItalic}, {"\\textsf", MathFont::SansSerif}, {"\\texttt", MathFont::Typewriter}, {"\\textup", MathFont::Main}, {"\\textmd", MathFont::Main}};

inline constexpr std::string_view kAccents[] = {"\\acute", "\\grave", "\\ddot", "\\tilde", "\\bar", "\\breve", "\\check", "\\hat", "\\vec", "\\dot", "\\mathring"};

struct Sized { uint8_t level = 0; MathClass cls = MathClass::Ord; };
inline constexpr Named<Sized> kSized[] = {
    {"\\big", {1}}, {"\\Big", {2}}, {"\\bigg", {3}}, {"\\Bigg", {4}},
    {"\\bigl", {1, MathClass::Open}}, {"\\Bigl", {2, MathClass::Open}}, {"\\biggl", {3, MathClass::Open}}, {"\\Biggl", {4, MathClass::Open}},
    {"\\bigr", {1, MathClass::Close}}, {"\\Bigr", {2, MathClass::Close}}, {"\\biggr", {3, MathClass::Close}}, {"\\Biggr", {4, MathClass::Close}},
    {"\\bigm", {1, MathClass::Rel}}, {"\\Bigm", {2, MathClass::Rel}}, {"\\biggm", {3, MathClass::Rel}}, {"\\Biggm", {4, MathClass::Rel}}};

inline constexpr std::u16string_view kDelimiters = u"()[]{}⌊⌋⌈⌉∣∥⟨⟩/\\↑↓↕⇑⇓⇕⟮⟯⎰⎱";

inline constexpr Named<FractionKind> kInfixes[] = {{"\\over", {}}, {"\\atop", {.bar = false}}, {"\\choose", {.bar = false, .left = '(', .right = ')'}}, {"\\brace", {.bar = false, .left = '{', .right = '}'}}, {"\\brack", {.bar = false, .left = '[', .right = ']'}}};

inline constexpr Named<MathFont> kAlphabetSwitches[] = {{"\\rm", MathFont::Main}, {"\\bf", MathFont::MainBold}, {"\\it", MathFont::TextItalic}, {"\\sf", MathFont::SansSerif}, {"\\tt", MathFont::Typewriter}, {"\\cal", MathFont::Calligraphic}};
inline constexpr std::string_view kSizes[] = {"\\tiny", "\\sixptsize", "\\scriptsize", "\\footnotesize", "\\small", "\\normalsize", "\\large", "\\Large", "\\LARGE", "\\huge", "\\Huge"};
inline constexpr std::string_view kIgnored[] = {"\\relax", "\\nobreak", "\\allowbreak", "\\nonumber", "\\notag", "\\displaylimits"};

inline constexpr Named<MathStretch> kArrows[] = {
    {"\\xrightarrow", MathStretch::Right}, {"\\xleftarrow", MathStretch::Left}, {"\\xleftrightarrow", MathStretch::LeftRight}, {"\\xRightarrow", MathStretch::DoubleRight}, {"\\xLeftarrow", MathStretch::DoubleLeft}, {"\\xLeftrightarrow", MathStretch::DoubleLeftRight},
    {"\\xrightharpoonup", MathStretch::HarpoonRightUp}, {"\\xrightharpoondown", MathStretch::HarpoonRightDown}, {"\\xleftharpoonup", MathStretch::HarpoonLeftUp}, {"\\xleftharpoondown", MathStretch::HarpoonLeftDown}, {"\\xtwoheadrightarrow", MathStretch::TwoHeadRight}, {"\\xtwoheadleftarrow", MathStretch::TwoHeadLeft},
    {"\\xmapsto", MathStretch::MapsTo}, {"\\xlongequal", MathStretch::LongEqual}, {"\\xrightleftharpoons", MathStretch::RightLeftHarpoons}, {"\\xleftrightharpoons", MathStretch::LeftRightHarpoons}, {"\\xrightleftarrows", MathStretch::RightLeftArrows}, {"\\xtofrom", MathStretch::ToFrom}, {"\\xrightequilibrium", MathStretch::RightEquilibrium}, {"\\xleftequilibrium", MathStretch::LeftEquilibrium}};

struct WideKind { MathStretch stretch = MathStretch::Right; bool below = false; };
inline constexpr Named<WideKind> kWide[] = {
    {"\\overbrace", {MathStretch::OverBrace}}, {"\\underbrace", {MathStretch::UnderBrace, true}}, {"\\overbracket", {MathStretch::OverBracket}}, {"\\underbracket", {MathStretch::UnderBracket, true}},
    {"\\widehat", {MathStretch::Hat}}, {"\\widetilde", {MathStretch::Tilde}}, {"\\utilde", {MathStretch::Tilde, true}}, {"\\overrightarrow", {MathStretch::Right}}, {"\\overleftarrow", {MathStretch::Left}}, {"\\overleftrightarrow", {MathStretch::LeftRight}}, {"\\Overrightarrow", {MathStretch::DoubleRight}},
    {"\\overleftharpoon", {MathStretch::HarpoonLeftUp}}, {"\\overrightharpoon", {MathStretch::HarpoonRightUp}}, {"\\overlinesegment", {MathStretch::LineSegment}}, {"\\underrightarrow", {MathStretch::Right, true}}, {"\\underleftarrow", {MathStretch::Left, true}}, {"\\underleftrightarrow", {MathStretch::LeftRight, true}}, {"\\underlinesegment", {MathStretch::LineSegment, true}}};

inline constexpr Named<uint8_t> kBoxes[] = {
    {"\\mathllap", MathBox::kNoWidth | MathBox::kToTheLeft}, {"\\mathrlap", MathBox::kNoWidth}, {"\\mathclap", MathBox::kNoWidth | MathBox::kToBothSides}, {"\\vcenter", MathBox::kOnAxis}};

inline constexpr Named<MathEnclosure> kStrokes[] = {{"\\cancel", MathEnclosure::Cancel}, {"\\bcancel", MathEnclosure::BackCancel}, {"\\xcancel", MathEnclosure::CrossCancel}, {"\\sout", MathEnclosure::Strike}};

struct Environment {
    using Gaps = MathArray::Gaps;
    enum Argument : uint8_t { None, Columns, Count, Alignment };
    Gaps gaps = Gaps::Between;
    std::string_view columns = "c";
    char16_t left = 0, right = 0;
    MathStyle style = MathStyle::Text;
    float stretch = 1;
    bool loose = false, fenced = false;
    Argument argument = None;
};
namespace environments {
using Gaps = MathArray::Gaps;
inline constexpr Environment kAligned{.gaps = Gaps::Pairs, .columns = "rl", .style = MathStyle::Display, .loose = true}, kAlignedAt{.gaps = Gaps::None, .columns = "rl", .style = MathStyle::Display, .loose = true, .argument = Environment::Count},
    kGathered{.gaps = Gaps::None, .style = MathStyle::Display, .loose = true}, kEquation{.style = MathStyle::Display};
constexpr Environment matrix(char16_t left, char16_t right, bool starred = false) { return {.left = left, .right = right, .fenced = left != 0, .argument = starred ? Environment::Alignment : Environment::None}; }
constexpr Environment cases(char16_t left, char16_t right, MathStyle style) { return {.gaps = Gaps::Cases, .columns = "l", .left = left, .right = right, .style = style, .stretch = 1.2f, .fenced = true}; }
}
inline constexpr Named<Environment> kEnvironments[] = {
    {"matrix", environments::matrix(0, 0)}, {"pmatrix", environments::matrix('(', ')')}, {"bmatrix", environments::matrix('[', ']')}, {"Bmatrix", environments::matrix('{', '}')}, {"vmatrix", environments::matrix(u'∣', u'∣')}, {"Vmatrix", environments::matrix(u'∥', u'∥')},
    {"matrix*", environments::matrix(0, 0, true)}, {"pmatrix*", environments::matrix('(', ')', true)}, {"bmatrix*", environments::matrix('[', ']', true)}, {"Bmatrix*", environments::matrix('{', '}', true)}, {"vmatrix*", environments::matrix(u'∣', u'∣', true)}, {"Vmatrix*", environments::matrix(u'∥', u'∥', true)},
    {"array", {.gaps = MathArray::Gaps::Around, .argument = Environment::Columns}}, {"darray", {.gaps = MathArray::Gaps::Around, .style = MathStyle::Display, .argument = Environment::Columns}},
    {"smallmatrix", {.gaps = MathArray::Gaps::Narrow, .style = MathStyle::Script, .stretch = 0.5f}}, {"subarray", {.style = MathStyle::Script, .stretch = 0.5f, .argument = Environment::Columns}},
    {"cases", environments::cases('{', 0, MathStyle::Text)}, {"dcases", environments::cases('{', 0, MathStyle::Display)}, {"rcases", environments::cases(0, '}', MathStyle::Text)}, {"drcases", environments::cases(0, '}', MathStyle::Display)},
    {"aligned", environments::kAligned}, {"align", environments::kAligned}, {"align*", environments::kAligned}, {"split", environments::kAligned}, {"alignedat", environments::kAlignedAt}, {"alignat", environments::kAlignedAt}, {"alignat*", environments::kAlignedAt},
    {"gathered", environments::kGathered}, {"gather", environments::kGathered}, {"gather*", environments::kGathered}, {"equation", environments::kEquation}, {"equation*", environments::kEquation}};

inline constexpr Named<MathLength> kUnits[] = { // how much one of them is
    {"em", {MathLength::Em, 1}}, {"ex", {MathLength::Ex, 1}}, {"mu", {MathLength::Mu, 1}}, {"pt", {MathLength::Pt, 1}}, {"mm", {MathLength::Pt, 7227.0f / 2540}}, {"cm", {MathLength::Pt, 7227.0f / 254}}, {"in", {MathLength::Pt, 72.27f}}, {"bp", {MathLength::Pt, 803.0f / 800}}, {"px", {MathLength::Pt, 803.0f / 800}}, {"pc", {MathLength::Pt, 12}}};

inline constexpr Named<uint32_t> kColors[] = { // of CSS, as in KaTeX
    {"black", 0x000000}, {"white", 0xFFFFFF}, {"red", 0xFF0000}, {"green", 0x008000}, {"blue", 0x0000FF}, {"yellow", 0xFFFF00}, {"cyan", 0x00FFFF}, {"magenta", 0xFF00FF}, {"gray", 0x808080}, {"grey", 0x808080}, {"orange", 0xFFA500}, {"purple", 0x800080}, {"brown", 0xA52A2A}, {"pink", 0xFFC0CB}, {"lime", 0x00FF00}, {"teal", 0x008080}, {"olive", 0x808000}, {"navy", 0x000080}, {"maroon", 0x800000}, {"violet", 0xEE82EE},
    {"aqua", 0x00FFFF}, {"fuchsia", 0xFF00FF}, {"silver", 0xC0C0C0}, {"gold", 0xFFD700}, {"indigo", 0x4B0082}, {"turquoise", 0x40E0D0}, {"crimson", 0xDC143C}, {"coral", 0xFF7F50}, {"salmon", 0xFA8072}, {"tomato", 0xFF6347}, {"chocolate", 0xD2691E}, {"darkred", 0x8B0000}, {"darkgreen", 0x006400}, {"darkblue", 0x00008B}, {"darkorange", 0xFF8C00}, {"lightgray", 0xD3D3D3}, {"lightgreen", 0x90EE90}, {"lightblue", 0xADD8E6}, {"skyblue", 0x87CEEB}, {"steelblue", 0x4682B4}, {"royalblue", 0x4169E1}, {"dodgerblue", 0x1E90FF}, {"forestgreen", 0x228B22}, {"seagreen", 0x2E8B57}};

// ---- Text ----

inline constexpr char16_t kAcute = 0x2CA, kGrave = 0x2CB, kCircumflex = 0x2C6, kTilde = 0x2DC, kDiaeresis = 0xA8, kRing = 0x2DA, kCaron = 0x2C7, kCedilla = 0xB8;
inline constexpr Named<char16_t> kTextAccents[] = {{"\\'", kAcute}, {"\\`", kGrave}, {"\\^", kCircumflex}, {"\\~", kTilde}, {"\\\"", kDiaeresis}, {"\\r", kRing}, {"\\v", kCaron}, {"\\c", kCedilla}, {"\\=", 0x2C9}, {"\\u", 0x2D8}, {"\\.", 0x2D9}, {"\\H", 0x2DD}};

// Letters that the fonts of formulas only have in two parts.
struct Accented { std::u16string_view letters; std::string_view bases; char16_t accent; };
inline constexpr Accented kAccented[] = {
    {u"áéíóúýÁÉÍÓÚÝćńśźĆŃŚŹ", "aeiouyAEIOUYcnszCNSZ", kAcute}, {u"àèìòùÀÈÌÒÙ", "aeiouAEIOU", kGrave}, {u"âêîôûÂÊÎÔÛ", "aeiouAEIOU", kCircumflex}, {u"ãñõÃÑÕ", "anoANO", kTilde}, {u"äëïöüÿÄËÏÖÜ", "aeiouyAEIOU", kDiaeresis}, {u"åůÅŮ", "auAU", kRing}, {u"čěňřšžČĎĚŇŘŠŤŽ", "cenrszCDENRSTZ", kCaron}, {u"çşÇŞ", "csCS", kCedilla}};
