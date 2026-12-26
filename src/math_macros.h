// Commands of LaTeX math that stand for other LaTeX, as KaTeX defines them. "#1" is the argument.
#pragma once
#include <string_view>

const std::string_view *find_math_macro(std::string_view name); // null if there is none
