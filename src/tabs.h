// The open files. Only the active one is parsed; the others keep what is needed to come back to them.
#pragma once
#include "editor.h"

#include <cstdint>
#include <string>
#include <vector>

struct Tab {
    std::string path;
    std::vector<std::string> back, forward; // files shown in this tab before and after
    Editor::Parked parked;                  // caret and undo history while another tab is active
    float scroll = 0;                       // logical pixels
    bool deleted = false;                   // the file has disappeared
};

class TabList {
public:
    static constexpr size_t kHome = SIZE_MAX; // `active` while the home page is shown

    std::vector<Tab> tabs;
    size_t active = kHome;

    Tab *current() { return active < tabs.size() ? &tabs[active] : nullptr; }
    size_t find(std::string_view path) const; // kHome if it is not open

    void open(const std::string &path, bool new_tab); // switches to the file if it is open already; otherwise replaces the active one
    bool step_history(bool forward);
    void close(size_t index);
    void move(size_t from, size_t to);
    void cycle(bool forward);
    void moved(std::string_view from, std::string_view to); // a file or folder has a new path
    std::string take_closed(); // the most recently closed file; empty if there is none
    bool can_reopen() const { return !closed_.empty(); }

private:
    std::vector<std::string> closed_;
};
