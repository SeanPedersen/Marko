// Chemical formulas and units: \ce{…} and \pu{…} of the mhchem package.
#pragma once
#include <optional>
#include <string>
#include <string_view>

std::optional<std::string> chemistry_to_latex(std::string_view source, bool units); // empty if it is not valid
