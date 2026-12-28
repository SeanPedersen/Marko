// The symbols of LaTeX math and the measurements of the fonts they are drawn with, both taken from KaTeX.
#pragma once
#include <cstdint>
#include <optional>
#include <string_view>

enum class MathFont : uint8_t { Main, MainBold, Italic, Ams, Calligraphic, Size1, Size2, Size3, Size4, TextItalic, SansSerif, Typewriter, Script, Fraktur, BoldItalic, Count };

enum class SymbolGroup : uint8_t { Letter, Ord, BigOp, Bin, Rel, Open, Close, Punct, Inner, Accent }; // Letter: slanted unless a font is chosen

struct MathSymbol { std::string_view name; char16_t cp = 0; SymbolGroup group = SymbolGroup::Ord; bool ams = false; };

struct MathMetrics { float width = 0, height = 0, depth = 0, italic = 0, skew = 0; }; // in em; italic: how far a slanted letter leans out of its width

const MathSymbol *find_math_symbol(std::string_view name); // "\\alpha" or a single character; null if unknown
std::optional<MathMetrics> math_metrics(MathFont font, char32_t cp);
