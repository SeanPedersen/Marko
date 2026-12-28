// The fonts of formulas, which are part of the program. Pages of them that are never used take no memory.
#pragma once
#include "math_tables.h"

#include <span>

std::span<const unsigned char> math_font_file(MathFont font);
