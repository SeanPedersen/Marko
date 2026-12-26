// Watches directories rather than files, because a rename-over-save replaces the inode.
#include "../file_watch.h"
#include "../../paths.h"

#include <algorithm>
#include <unordered_map>

#include <sys/inotify.h>
#include <unistd.h>

const int FileWatch::kSettleMs = 0;

struct FileWatch::Native {
    int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    std::string file;
    std::unordered_map<int, std::string> directories; // by watch descriptor
    ~Native() { if (fd >= 0) close(fd); }
};

FileWatch::FileWatch() : native_(std::make_unique<Native>()) {}
FileWatch::~FileWatch() = default;
intptr_t FileWatch::handle() const { return native_->fd; }

void FileWatch::watch(const std::string &file, std::vector<std::string> folders) {
    constexpr uint32_t kEvents = IN_CLOSE_WRITE | IN_MOVED_FROM | IN_MOVED_TO | IN_CREATE | IN_DELETE | IN_ONLYDIR;
    auto &[fd, watched, directories] = *native_;
    if (fd < 0) return;
    watched = file;
    if (!file.empty()) folders.emplace_back(parent_path(file));
    std::erase_if(directories, [&](const auto &known) {
        if (std::ranges::contains(folders, known.second)) return false;
        inotify_rm_watch(fd, known.first);
        return true;
    });
    for (const std::string &folder : folders)
        if (const int id = inotify_add_watch(fd, folder.c_str(), kEvents); id >= 0) directories[id] = folder; // the same id if already watched
}

FileWatch::Changes FileWatch::read() {
    const auto &[fd, file, directories] = *native_;
    alignas(inotify_event) char buffer[4096];
    Changes changes;
    uint32_t move_cookie = 0;
    std::string moved_from;
    for (ssize_t n; (n = ::read(fd, buffer, sizeof(buffer))) > 0;) {
        for (ssize_t at = 0; at < n;) {
            const auto *event = reinterpret_cast<const inotify_event *>(buffer + at);
            at += (ssize_t)(sizeof(inotify_event) + event->len);
            if (event->mask & IN_Q_OVERFLOW) { changes.file = changes.folders = true; continue; }
            const auto directory = directories.find(event->wd);
            if (!event->len || directory == directories.end()) continue;
            const std::string path = join_path(directory->second, event->name);
            if (path == file && event->mask & (IN_CLOSE_WRITE | IN_MOVED_TO)) changes.file = true;
            if (event->name[0] != '.') changes.folders = true;
            if (event->mask & IN_MOVED_FROM) { move_cookie = event->cookie; moved_from = path; }
            if (event->mask & IN_MOVED_TO && event->cookie == move_cookie && !moved_from.empty()) changes.moved.emplace_back(std::move(moved_from), path);
        }
    }
    return changes;
}
