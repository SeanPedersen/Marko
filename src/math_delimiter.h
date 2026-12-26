// Brackets, bars, arrows and root signs of any height: a letter in the smallest size that is high enough, or one put together from pieces.
#pragma once
#include "math.h"

struct MathPiece { float width = 0, height = 0, depth = 0; bool valid = true; }; // drawn at x = 0

// `size`: of the surrounding style. Centred ones stand around the axis, the height of a minus sign.
MathPiece fit_delimiter(char16_t cp, float least_height, float size, bool centered, Formula &out);
MathPiece sized_delimiter(char16_t cp, int level, float size, Formula &out); // \big, \Big, \bigg, \Bigg

struct RootSign { MathPiece piece; float rule = 0, bar = 0, bar_from = 0; }; // rule: the thickness as TeX counts it; bar: as it is drawn, from `bar_from` on
RootSign fit_root_sign(float least_height, float size, Formula &out); // its top is at y = 0
