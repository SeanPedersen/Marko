// Reports changes to the open file, including editors that save by replacing it, and to the folders shown in the sidebar.
#pragma once
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class FileWatch {
public:
    struct Changes {
        bool file = false, folders = false;
        std::vector<std::pair<std::string, std::string>> moved; // old and new path; may also be a backup made while saving
    };

    FileWatch();
    ~FileWatch();
    FileWatch(const FileWatch &) = delete;
    FileWatch &operator=(const FileWatch &) = delete;

    void watch(const std::string &file, std::vector<std::string> folders);
    int fd() const { return fd_; }
    Changes read(); // drains pending notifications

private:
    int fd_ = -1;
    std::string file_;
    std::unordered_map<int, std::string> directories_; // by watch descriptor
};
