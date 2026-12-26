// Watches the directory rather than the file, because a rename-over-save replaces the inode.
#include "file_watch.h"

#include <cstddef>
#include <cstring>
#include <filesystem>

#include <sys/inotify.h>
#include <unistd.h>

FileWatch::FileWatch() : fd_(inotify_init1(IN_NONBLOCK | IN_CLOEXEC)) {}
FileWatch::~FileWatch() { if (fd_ >= 0) close(fd_); }

void FileWatch::watch(const std::string &path) {
    if (fd_ < 0) return;
    if (watch_ >= 0) inotify_rm_watch(fd_, watch_);
    const std::filesystem::path file(path);
    name_ = file.filename().string();
    const std::string directory = file.has_parent_path() ? file.parent_path().string() : ".";
    watch_ = inotify_add_watch(fd_, directory.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO);
}

bool FileWatch::changed() {
    alignas(inotify_event) char buffer[4096];
    bool matched = false;
    for (ssize_t n; (n = read(fd_, buffer, sizeof(buffer))) > 0;) {
        for (ssize_t at = 0; at < n;) {
            const auto *event = reinterpret_cast<const inotify_event *>(buffer + at);
            if (event->len && name_ == event->name) matched = true;
            at += (ssize_t)(sizeof(inotify_event) + event->len);
        }
    }
    return matched;
}
