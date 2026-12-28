// A small zlib compressor for what goes into PDF files.
#pragma once
#include <string>
#include <string_view>

std::string zlib_compress(std::string_view data);
