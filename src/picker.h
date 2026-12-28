// The "Open file" and "Open folder" dialog: one directory at a time, filtered by what is typed.
#pragma once
#include <string>
#include <string_view>
#include <vector>

class Picker {
public:
    struct Entry { std::string name; bool directory = false; };

    void open(bool for_folders, std::string directory);
    void filter(std::string_view typed); // text starting with / or ~ is a path to go to
    void enter(const std::string &directory);
    void move_selection(int by);

    bool for_folders() const { return for_folders_; }
    const std::string &directory() const { return directory_; }
    const std::vector<Entry> &entries() const { return entries_; }
    size_t selected() const { return selected_; } // may be out of range when nothing matches
    std::string path_of(size_t entry) const;

private:
    void list(std::string_view wanted);

    bool for_folders_ = false;
    std::string directory_, base_; // base_: where relative filters apply after typing a path
    std::vector<Entry> entries_;
    size_t selected_ = 0;
};
