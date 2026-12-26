// Splits a Markdown source line into its structural prefix ("> ", "  - [x] ", "## ") and its content.
#pragma once
#include <cstddef>
#include <string>
#include <string_view>

struct LinePrefix {
    size_t container = 0;  // end of indentation and quote markers
    size_t list_end = 0;   // end of the list marker; equals `container` without one
    size_t task_end = 0;   // end of "[ ] "
    size_t content = 0;    // start of the text, after heading marks
    int number = 0;        // ordered lists
    char bullet = 0;       // '-', '*', '+', or the '.' / ')' of an ordered list
    int heading = 0;
    bool has_list() const { return bullet != 0; }
    bool has_task() const { return task_end > list_end; }
};

LinePrefix parse_line_prefix(std::string_view line);
bool is_unfinished_marker(std::string_view content); // "#", "-", "1.", "```c", "---": still being typed

size_t line_start(std::string_view source, size_t at);
size_t line_end(std::string_view source, size_t at);
inline std::string_view line_at(std::string_view source, size_t at) { return source.substr(line_start(source, at), line_end(source, at) - line_start(source, at)); }
bool is_blank(std::string_view text);
