// Reports changes to the open file, including editors that save by replacing it, and to the folders shown in the sidebar.
#pragma once
#include "wait.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

class FileWatch {
public:
    static const int kSettleMs; // how long a program may still be writing when a change is reported; 0: it is done

    struct Changes {
        bool file = false, folders = false;
        std::vector<std::pair<std::string, std::string>> moved; // old and new path; may also be a backup made while saving
    };

    FileWatch();
    ~FileWatch();
    FileWatch(const FileWatch &) = delete;
    FileWatch &operator=(const FileWatch &) = delete;

    void watch(const std::string &file, std::vector<std::string> folders);
    intptr_t handle() const; // ready when `read` has something to report
    Changes read(); // drains pending notifications

private:
    struct Native;
    std::unique_ptr<Native> native_;
};
