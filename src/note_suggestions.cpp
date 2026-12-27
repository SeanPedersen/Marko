// See note_suggestions.h.
#include "note_suggestions.h"
#include "paths.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <tuple>

namespace fs = std::filesystem;

namespace {

constexpr size_t kMaxNotes = 50'000;
constexpr std::string_view kEndsTarget = "[]|#\n"; // cannot be part of the name in a link
constexpr std::string_view kOpen = "[[", kClose = "]]";

bool in_code(const Document &doc, uint32_t text) {
    if (doc.plain) return true;
    if (doc.blocks.empty()) return false;
    if (doc.blocks[block_at(doc, text)].kind == BlockKind::Code) return true;
    return std::ranges::any_of(doc.spans, [&](const Span &s) { return (s.style & kCode) && s.begin < text && s.end >= text; });
}

bool has_letters_in_order(std::string_view text, std::string_view wanted) {
    for (const char c : wanted) {
        const size_t at = find_ignoring_ascii_case(text, {&c, 1}, 0);
        if (at == text.npos) return false;
        text.remove_prefix(at + 1);
    }
    return true;
}

std::string_view note_name(std::string_view note) { return file_stem(file_name(note)); }

enum class Match : uint8_t { Whole, Start, Inside, Folder, Letters, None }; // best first

Match match_note(std::string_view note, std::string_view query) {
    const std::string_view name = note_name(note);
    if (query.empty() || equal_ignoring_ascii_case(name, query)) return Match::Whole;
    const size_t at = find_ignoring_ascii_case(name, query, 0);
    if (at != name.npos) return at == 0 ? Match::Start : Match::Inside;
    if (find_ignoring_ascii_case(note, query, 0) != note.npos) return Match::Folder;
    return has_letters_in_order(name, query) ? Match::Letters : Match::None;
}

} // namespace

std::optional<NoteQuery> note_query(const EditContext &c) {
    if (!c.selection.empty() || in_code(c.doc, c.caret) || c.caret_source > c.source.size()) return {};
    const std::string_view before = c.source.substr(0, c.caret_source);
    const size_t last = before.find_last_of(kEndsTarget), begin = last + 1;
    if (last == before.npos || last == 0 || before.substr(last - 1, 2) != kOpen) return {};
    if (last >= 2 && before[last - 2] == '\\') return {};
    const std::string_view text = before.substr(begin);
    if (text.starts_with(' ')) return {};
    return NoteQuery{begin, text};
}

EditResult complete_note(const EditContext &c, std::string_view target) {
    const auto query = note_query(c);
    if (!query) return {};
    size_t end = std::min(c.source.find_first_of(kEndsTarget, c.caret_source), c.source.size());
    const std::string_view rest = c.source.substr(end);
    const size_t close = rest.find(kClose);
    const bool closed = close != rest.npos && rest.substr(0, close).find_first_of("[\n") == rest.npos;
    if (!closed) end = c.caret_source;
    else if (rest.starts_with('|') && end > c.caret_source && c.source[end - 1] == '\\') end--; // "\|", the form for tables
    const std::string written = std::string(target) + std::string(closed ? "" : kClose);
    std::string source(c.source);
    source.replace(query->begin, end - query->begin, written);
    const size_t caret = source.find(kClose, query->begin) + kClose.size();
    return Edited{std::move(source), caret};
}

void NoteList::start(const std::string &root) {
    *this = {};
    if (root.empty()) return;
    root_ = root;
    directories_.push_back(root);
}

void NoteList::step(int budget_ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(budget_ms);
    const size_t prefix = root_.size() + (root_.ends_with('/') ? 0 : 1);
    while (running() && std::chrono::steady_clock::now() < deadline) {
        const std::string directory = std::move(directories_.back());
        directories_.pop_back();
        std::error_code ec;
        for (fs::directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string path = it->path().generic_string();
            const std::string_view name = file_name(path);
            std::error_code unreadable;
            if (name.starts_with('.')) continue;
            if (it->is_directory(unreadable)) { if (!it->is_symlink(unreadable) && !is_generated_directory(name)) directories_.push_back(path); } // links may form loops
            else if (is_markdown(name) && name.find_first_of(kEndsTarget) == name.npos) notes_.push_back(path.substr(prefix));
        }
        if (notes_.size() >= kMaxNotes) directories_.clear();
    }
}

std::vector<std::string> best_notes(const std::vector<std::string> &notes, std::string_view query, size_t limit) {
    struct Ranked { Match match; size_t length; const std::string *note; };
    std::vector<Ranked> found;
    for (const std::string &note : notes) {
        if (const Match match = match_note(note, query); match != Match::None) found.push_back({match, query.empty() ? 0 : note_name(note).size(), &note});
    }
    const auto better = [](const Ranked &a, const Ranked &b) { return std::tie(a.match, a.length, *a.note) < std::tie(b.match, b.length, *b.note); };
    const size_t count = std::min(limit, found.size());
    std::ranges::partial_sort(found, found.begin() + (ptrdiff_t)count, better);
    std::vector<std::string> best;
    for (size_t i = 0; i < count; i++) best.push_back(*found[i].note);
    return best;
}

std::string note_target(const std::vector<std::string> &notes, std::string_view note) {
    const std::string_view name = note_name(note), with_folders = note.substr(0, note.size() - file_name(note).size() + name.size());
    const bool shared = std::ranges::count_if(notes, [&](const std::string &other) { return equal_ignoring_ascii_case(note_name(other), name); }) > 1;
    return std::string(shared && with_folders.find_first_of(kEndsTarget) == with_folders.npos ? with_folders : name);
}
