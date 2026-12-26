// Reports changes to one file, including editors that save by replacing it.
#pragma once
#include <string>

class FileWatch {
public:
    FileWatch();
    ~FileWatch();
    FileWatch(const FileWatch &) = delete;
    FileWatch &operator=(const FileWatch &) = delete;

    void watch(const std::string &path);
    int fd() const { return fd_; }
    bool changed(); // drains pending notifications

private:
    int fd_ = -1, watch_ = -1;
    std::string name_;
};
