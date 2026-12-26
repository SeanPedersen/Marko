// Lightweight syntax colouring shared by code blocks and source files.
#pragma once
#include "document.h"

// Appends spans covering text[begin, end) of `doc`.
void highlight_code(Document &doc, uint32_t begin, uint32_t end, std::string_view language);
