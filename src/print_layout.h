// Sets a document on paper: always dark on white, whatever the theme, and without anything of the window around it.
#pragma once
#include "document.h"
#include "font.h"

#include <string>
#include <string_view>

struct Paper { float width = 0, height = 0; }; // points
Paper usual_paper(); // Letter where that is common, otherwise A4

std::string document_as_pdf(const Document &doc, Fonts &fonts, Typeface typeface, std::string_view title, Paper paper);
