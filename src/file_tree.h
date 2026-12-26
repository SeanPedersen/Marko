// The folder shown in the sidebar, kept as a flat list of visible rows. Closed folders are never read.
#pragma once
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

struct TreeRow {
    std::string path;
    uint32_t depth = 0;
    bool directory = false, expanded = false, document = false, pinned = false;
    std::string_view name() const;
};

class FileTree {
public:
    using PathSet = std::set<std::string, std::less<>>;

    void open(std::string root, PathSet expanded, PathSet pinned, bool sort_by_time);
    void refresh(); // reads the visible folders again
    void toggle(const std::string &directory);
    void expand(const std::string &directory);
    void toggle_pin(const std::string &path);
    void toggle_sort();
    void moved(std::string_view from, std::string_view to); // keeps pins and open folders attached to what moved

    const std::string &root() const { return root_; }
    const std::vector<TreeRow> &rows() const { return rows_; }
    const PathSet &expanded() const { return expanded_; } // may name folders of other roots
    const PathSet &pinned() const { return pinned_; }
    bool sorted_by_time() const { return sort_by_time_; }
    std::vector<std::string> visible_directories() const; // the root and every open folder

private:
    void append_directory(const std::string &directory, uint32_t depth);

    std::string root_;
    PathSet expanded_, pinned_;
    bool sort_by_time_ = false;
    std::vector<TreeRow> rows_;
};
