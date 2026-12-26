// See editor.h.
#include "editor.h"
#include "file_store.h"
#include "line_prefix.h"

#include <algorithm>

namespace {

constexpr size_t kMaxHistoryBytes = 4u << 20;

bool is_word_char(char32_t cp) { return cp == '_' || (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp < 0x2000); }

} // namespace

void Editor::reset() {
    const uint32_t next = revision + 1;
    *this = {};
    revision = next;
}

bool Editor::open(const std::string &path, std::string &error) {
    TextFile file;
    if (!read_text_file(path, file, error)) return false;
    reset();
    path_ = path;
    doc = parse_document(path, std::move(file.text));
    return true;
}

bool Editor::begin_editing(const std::string &path, std::string &error) {
    TextFile file;
    const bool exists = file_exists(path);
    if (exists && !read_text_file(path, file, error)) return false;
    if (exists && !file.format.lossless) {
        error = file.format.encoding == TextFormat::Encoding::Unknown ? "Read-only: this file is not UTF-8 or UTF-16" : "Read-only: mixed line endings or binary data";
        return false;
    }
    reset();
    path_ = path;
    format_ = file.format;
    disk_hash_ = file.hash;
    on_disk_ = exists;
    start(std::move(file.text));
    return true;
}

void Editor::begin_text(std::string path, std::string source) {
    reset();
    path_ = std::move(path);
    start(std::move(source));
}

void Editor::start(std::string source) {
    source_ = std::move(source);
    saved_ = source_;
    editing_ = true;
    parse(source_.empty() ? 0 : kNoCaret);
    focus = anchor = 0;
    if (!doc.blocks.empty()) focus = anchor = is_caret_stop(doc, 0) ? 0 : next_stop(0, true);
    caret_source_ = source_before(doc, focus).value_or(0);
}

void Editor::close() { reset(); }

Editor::Parked Editor::park() { return {caret_source_, disk_hash_, on_disk_, std::move(undo_), std::move(redo_)}; }

void Editor::restore(Parked parked) {
    if (!editing_) return;
    if (parked.disk_hash == disk_hash_) { undo_ = std::move(parked.undo); redo_ = std::move(parked.redo); }
    set_caret(text_from_source(doc, std::min(parked.caret, source_.size())), false);
}

bool Editor::changed_on_disk() const {
    TextFile file;
    std::string error;
    return on_disk_ && read_text_file(path_, file, error) && file.hash != disk_hash_;
}

Editor::SaveResult Editor::save(bool overwrite, std::string &error) {
    if (!editing_) return SaveResult::Saved;
    if (!overwrite && (changed_on_disk() || (!on_disk_ && file_exists(path_)))) return SaveResult::ChangedOnDisk;
    if (!write_text_file(path_, source_, format_, disk_hash_, error)) return SaveResult::Failed;
    saved_ = source_;
    on_disk_ = true;
    return SaveResult::Saved;
}

void Editor::parse(size_t caret, size_t open_formula) {
    doc = parse_document(path_, source_, {.editable = true, .caret = caret, .open_formula = open_formula});
    transient_ = caret != kNoCaret;
    revision++;
}

// Stores only the part that differs, so history stays small even in large files.
void Editor::commit(Edited edited, bool typing) {
    const std::string &next = edited.source;
    const size_t shorter = std::min(source_.size(), next.size());
    const size_t head = (size_t)(std::mismatch(source_.begin(), source_.begin() + (ptrdiff_t)shorter, next.begin()).first - source_.begin());
    size_t tail = 0;
    while (tail < shorter - head && source_[source_.size() - 1 - tail] == next[next.size() - 1 - tail]) tail++;
    Change change{.at = head, .removed = source_.substr(head, source_.size() - head - tail), .inserted = next.substr(head, next.size() - head - tail), .caret_before = caret_source_, .caret_after = edited.caret, .typing = typing};
    if (!change.removed.empty() || !change.inserted.empty()) {
        redo_.clear();
        Change *last = undo_.empty() ? nullptr : &undo_.back();
        const bool continues = typing && last && last->typing && change.removed.empty() && last->at + last->inserted.size() == change.at && last->caret_after == caret_source_ && !(change.inserted == " " && !last->inserted.ends_with(' '));
        if (continues) { last->inserted += change.inserted; last->caret_after = change.caret_after; }
        else undo_.push_back(std::move(change));
        trim_history();
    }
    source_ = std::move(edited.source);
    caret_source_ = std::min(edited.caret, source_.size());
    parse(caret_source_, doc.open_formula.end ? caret_source_ : kNoCaret);
    focus = text_from_source(doc, caret_source_);
    anchor = edited.anchor ? text_from_source(doc, *edited.anchor) : focus;
}

void Editor::trim_history() {
    size_t bytes = 0, keep = undo_.size();
    while (keep > 0 && bytes < kMaxHistoryBytes) { keep--; bytes += sizeof(Change) + undo_[keep].removed.size() + undo_[keep].inserted.size(); }
    undo_.erase(undo_.begin(), undo_.begin() + (ptrdiff_t)keep);
}

void Editor::replay(const Change &change, bool forward) {
    source_.replace(change.at, forward ? change.removed.size() : change.inserted.size(), forward ? change.inserted : change.removed);
    caret_source_ = forward ? change.caret_after : change.caret_before;
    parse(caret_source_, doc.open_formula.end ? caret_source_ : kNoCaret);
    anchor = focus = text_from_source(doc, caret_source_);
}

bool Editor::edit(const Operation &operation) {
    if (!editing_) return false;
    auto edited = operation(context());
    if (!edited) return false;
    commit(std::move(*edited), false);
    return true;
}

bool Editor::type(std::string_view text) {
    if (!editing_) return false;
    auto edited = insert_text(context(), text);
    if (!edited) return false;
    commit(std::move(*edited), selection().empty() && text != "\n");
    return true;
}

bool Editor::enter() {
    const bool replaces = !selection().empty();
    if (!edit(insert_paragraph)) return false;
    return !replaces || edit(insert_paragraph);
}

bool Editor::replace_ranges(const std::vector<TextRange> &ranges, std::string_view replacement) {
    if (!editing_ || ranges.empty()) return false;
    const std::string original = source_;
    std::string next = source_;
    size_t caret = caret_source_;
    // Back to front, so earlier positions stay valid.
    for (auto r = ranges.rbegin(); r != ranges.rend(); ++r) {
        const auto at = source_after(doc, r->begin);
        const EditContext here{doc, next, *r, r->end, at.value_or(0)};
        if (!at) continue;
        if (auto edited = insert_text(here, replacement)) { next = std::move(edited->source); caret = edited->caret; }
    }
    if (next == original) return false;
    commit({std::move(next), caret}, false);
    return true;
}

bool Editor::undo() {
    if (undo_.empty()) return false;
    const Change change = std::move(undo_.back());
    undo_.pop_back();
    replay(change, false);
    redo_.push_back(change);
    return true;
}

bool Editor::redo() {
    if (redo_.empty()) return false;
    const Change change = std::move(redo_.back());
    redo_.pop_back();
    replay(change, true);
    undo_.push_back(change);
    return true;
}

// ---- Caret ----

void Editor::set_caret(uint32_t text, bool extend) {
    if (!editing_) { focus = text; if (!extend) anchor = text; return; }
    if (!is_caret_stop(doc, text)) {
        const uint32_t before = next_stop(text, false), after = next_stop(text, true);
        const bool has_before = is_caret_stop(doc, before), has_after = is_caret_stop(doc, after);
        if (!has_before && !has_after) return;
        text = !has_after || (has_before && text - before <= after - text) ? before : after;
    }
    if (text == focus && extend == (anchor != focus)) return;
    const size_t source = source_before(doc, text).value_or(caret_source_);
    const size_t anchor_source = source_before(doc, anchor).value_or(source);
    if (transient_ && source != caret_source_) { // forget the blank line that only existed for the caret
        parse(kNoCaret, doc.open_formula.touches(source) ? source : kNoCaret);
        text = text_from_source(doc, source);
        anchor = text_from_source(doc, anchor_source);
    }
    focus = text;
    if (!extend) anchor = text;
    caret_source_ = source_before(doc, text).value_or(source);
}

bool Editor::update_open_formula() {
    if (!editing_ || anchor != focus) return false;
    const auto at_caret = [&](const Span &s) {
        if (s.formula == kNoFormula) return false;
        const auto begin = source_after(doc, s.begin), end = source_before(doc, s.end);
        return begin && end && caret_source_ >= *begin && caret_source_ <= *end;
    };
    const bool left = doc.open_formula.end && !doc.open_formula.touches(caret_source_);
    if (!left && (doc.formulas.empty() || std::ranges::none_of(doc.spans, at_caret))) return false;
    parse(transient_ ? caret_source_ : kNoCaret, caret_source_);
    focus = anchor = text_from_source(doc, caret_source_);
    return true;
}

void Editor::enter_formula(uint32_t text) {
    const auto begin = source_after(doc, text);
    if (!editing_ || !begin) return;
    caret_source_ = source_.find_first_not_of('$', *begin);
    if (source_[caret_source_] == '\n') caret_source_ += 1 + parse_line_prefix(std::string_view(source_).substr(caret_source_ + 1)).container;
    parse(kNoCaret, caret_source_);
    focus = anchor = text_from_source(doc, caret_source_);
}

void Editor::set_caret_at_end() {
    if (doc.plain) return set_caret((uint32_t)doc.text.size(), false);
    const Block *last = doc.blocks.empty() ? nullptr : &doc.blocks.back();
    if (last && (last->kind == BlockKind::Paragraph || last->kind == BlockKind::Heading) && !last->html) return set_caret(last->text_end, false);
    std::string next = source_;
    if (!next.empty()) next += next.ends_with("\n\n") ? "" : next.ends_with('\n') ? "\n" : "\n\n";
    const size_t end = next.size();
    commit({std::move(next), end}, false);
}

uint32_t Editor::next_stop(uint32_t text, bool forward) const {
    const auto size = (uint32_t)doc.text.size();
    uint32_t at = text;
    while (forward ? at < size : at > 0) {
        at = (uint32_t)(forward ? next_cluster(doc.text, at) : previous_cluster(doc.text, at));
        if (is_caret_stop(doc, at)) return at;
    }
    return text;
}

uint32_t Editor::next_word(uint32_t text, bool forward) const {
    const auto word_beside = [&](uint32_t at) {
        if (forward ? at >= doc.text.size() : at == 0) return false;
        return is_word_char(decode_utf8(doc.text, forward ? at : previous_char(doc.text, at)).cp);
    };
    uint32_t at = next_stop(text, forward);
    while (true) {
        const bool boundary = word_beside(at) != word_beside(next_stop(at, !forward)) || !word_beside(at);
        const uint32_t next = next_stop(at, forward);
        const char32_t behind = forward ? decode_utf8(doc.text, previous_char(doc.text, at)).cp : decode_utf8(doc.text, at).cp;
        if (next == at || (is_word_char(behind) && boundary && !word_beside(at))) return at;
        at = next;
    }
}
