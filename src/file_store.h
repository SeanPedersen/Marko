// Reads text files in any supported encoding and replaces them atomically.
#pragma once
#include "text.h"

#include <cstddef>
#include <string>

struct TextFile {
    std::string text;
    TextFormat format;
    size_t hash = 0; // of the bytes on disk
};

bool read_text_file(const std::string &path, TextFile &out, std::string &error);
bool file_exists(const std::string &path);
bool write_text_file(const std::string &path, std::string_view text, const TextFormat &format, size_t &hash, std::string &error);
