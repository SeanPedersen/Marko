// Finds the file that a link such as [[Note]], [[folder/Note]] or [[Note.md]] names.
#pragma once
#include <optional>
#include <string>
#include <string_view>

// Looks next to the linking file first, then breadth-first below `root`; case does not matter.
std::optional<std::string> find_linked_note(const std::string &root, std::string_view target, const std::string &linking_file);
