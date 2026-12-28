// Arrows, braces, brackets and hats of any width, put together from letters and bars.
#pragma once
#include "math.h"
#include "math_parse.h"

struct StretchShape { float height = 0, least_width = 0; }; // in units of the text size around
StretchShape stretch_shape(MathStretch kind, int covered_symbols); // the latter only counts for hats

void draw_stretch(MathStretch kind, float width, float size, Formula &out); // from x = 0 on, its middle at y = 0
