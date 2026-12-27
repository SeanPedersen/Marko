// Suggests notes while a [[link]] is typed: what has been typed so far, which notes match it, and how the chosen one is written.
#pragma once
#include "source_edit.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct NoteQuery { size_t begin = 0; std::string_view text; }; // `begin`: in the source, behind the brackets

std::optional<NoteQuery> note_query(const EditContext &c); // empty unless the caret is in the target of a link, finished or not
EditResult complete_note(const EditContext &c, std::string_view target); // closes the link if it is still open

// The Markdown files below a folder, listed in small steps so typing stays smooth.
class NoteList {
public:
    void start(const std::string &root);
    void step(int budget_ms); // continues where the last step stopped
    bool running() const { return !directories_.empty(); }
    const std::vector<std::string> &notes() const { return notes_; } // relative to the folder

private:
    std::string root_;
    std::vector<std::string> directories_; // still to do
    std::vector<std::string> notes_;
};

std::vector<std::string> best_notes(const std::vector<std::string> &notes, std::string_view query, size_t limit); // best first
std::string note_target(const std::vector<std::string> &notes, std::string_view note); // its name, with folders if others have the same one
