// The open document with its selection, plus source, undo history and saving unless it is read-only.
#pragma once
#include "document.h"
#include "source_edit.h"
#include "text.h"

#include <functional>
#include <string>
#include <vector>

class Editor {
public:
    enum class SaveResult : uint8_t { Saved, ChangedOnDisk, Failed };

    bool open(const std::string &path, std::string &error);         // read-only
    bool begin_editing(const std::string &path, std::string &error); // a missing file starts empty
    void begin_text(std::string path, std::string source); // text that is not a file of its own; it must not be saved
    void close(); // no document at all
    SaveResult save(bool overwrite, std::string &error);
    bool changed_on_disk() const;

    bool editing() const { return editing_; }
    bool dirty() const { return editing_ && source_ != saved_; }
    bool on_disk() const { return on_disk_; } // the file existed when it was opened or last saved
    const std::string &path() const { return path_; }
    void set_path(std::string path) { path_ = std::move(path); } // after the file was renamed
    const std::string &source() const { return source_; }
    size_t caret_source() const { return caret_source_; }

    EditContext context() const { return {doc, source_, selection(), focus, caret_source_}; }
    using Operation = std::function<EditResult(const EditContext &)>;
    bool edit(const Operation &operation); // applies, records undo and parses again; false if nothing changed
    bool type(std::string_view text);      // insertion; consecutive ones are undone together
    bool enter();
    bool replace_ranges(const std::vector<TextRange> &ranges, std::string_view replacement);
    bool undo();
    bool redo();

    void set_caret(uint32_t text, bool extend); // moves the caret; `extend` keeps the anchor
    void set_caret_at_end();                    // below the last block, adding a paragraph if it cannot hold text
    bool update_open_formula();                  // shows the formula at the caret as it is written and sets the one that was left; true if anything changed
    void enter_formula(uint32_t text);           // after a click on it; `text`: where it stands
    uint32_t next_stop(uint32_t text, bool forward) const;
    uint32_t next_word(uint32_t text, bool forward) const;
    TextRange selection() const { return {std::min(anchor, focus), std::max(anchor, focus)}; }

    struct Parked; // what brings an unchanged file back exactly as it was left
    Parked park();                // nothing may be unsaved; call open or begin_editing next
    void restore(Parked parked);  // the undo history only if the file is still the same

    Document doc;
    uint32_t anchor = 0, focus = 0;
    uint32_t revision = 0; // changes whenever `doc` does

    struct Change { size_t at = 0; std::string removed, inserted; size_t caret_before = 0, caret_after = 0; bool typing = false; };
    struct Parked { size_t caret = 0, disk_hash = 0; bool on_disk = false; std::vector<Change> undo, redo; };

private:
    void commit(Edited edited, bool typing);
    void replay(const Change &change, bool forward);
    void parse(size_t caret, size_t open_formula = kNoCaret);
    void trim_history();
    void reset();
    void start(std::string source);

    std::string path_, source_, saved_;
    TextFormat format_;
    size_t disk_hash_ = 0;
    bool editing_ = false, on_disk_ = false, transient_ = false; // transient_: the parse contains help for a blank line at the caret
    size_t caret_source_ = 0;
    std::vector<Change> undo_, redo_;
};
