// See file_watch.h. FSEvents reports on a thread of its own; a pipe wakes the event loop.
#include "../file_watch.h"
#include "../../paths.h"
#include "../files.h"

#include <CoreServices/CoreServices.h>

#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <span>
#include <utility>

#include <fcntl.h>
#include <unistd.h>

const int FileWatch::kSettleMs = 100; // unlike Linux, macOS does not tell when a program has finished writing

struct FileWatch::Native {
    int wake[2] = {-1, -1}; // read end, write end
    dispatch_queue_t queue = dispatch_queue_create("marko.files", DISPATCH_QUEUE_SERIAL);
    FSEventStreamRef stream = nullptr;

    std::mutex mutex; // guards everything below
    std::string file;
    std::vector<std::string> folders, real_folders; // the same ones, as asked for and without symbolic links, which is how they are reported
    Changes changes;

    Native() {
        if (pipe(wake) != 0) return;
        for (const int end : wake) {
            fcntl(end, F_SETFD, FD_CLOEXEC);
            fcntl(end, F_SETFL, O_NONBLOCK);
        }
    }
    ~Native() {
        stop();
        dispatch_release(queue);
        for (const int end : wake) if (end >= 0) close(end);
    }

    void stop() {
        if (!stream) return;
        FSEventStreamStop(stream);
        FSEventStreamInvalidate(stream);
        FSEventStreamRelease(stream);
        dispatch_sync_f(queue, nullptr, [](void *) {}); // a last report may still be running
        stream = nullptr;
    }

    void start(const std::vector<std::string> &directories) {
        constexpr CFTimeInterval kLatencySeconds = 0.05;
        constexpr FSEventStreamCreateFlags kFlags = kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagNoDefer;
        if (directories.empty()) return;
        CFMutableArrayRef paths = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks);
        for (const std::string &directory : directories) {
            CFStringRef path = CFStringCreateWithFileSystemRepresentation(nullptr, directory.c_str());
            if (!path) continue;
            CFArrayAppendValue(paths, path);
            CFRelease(path);
        }
        FSEventStreamContext context{0, this, nullptr, nullptr, nullptr};
        stream = FSEventStreamCreate(nullptr, reported, &context, paths, kFSEventStreamEventIdSinceNow, kLatencySeconds, kFlags);
        CFRelease(paths);
        if (!stream) return;
        FSEventStreamSetDispatchQueue(stream, queue);
        FSEventStreamStart(stream);
    }

    static void reported(ConstFSEventStreamRef, void *self, size_t count, void *paths, const FSEventStreamEventFlags *flags, const FSEventStreamEventId *) {
        static_cast<Native *>(self)->collect(static_cast<const char *const *>(paths), {flags, count});
    }

    void collect(const char *const *paths, std::span<const FSEventStreamEventFlags> flags) {
        const std::lock_guard lock(mutex);
        bool relevant = false;
        std::string moved_from;
        for (size_t i = 0; i < flags.size(); i++) {
            if (flags[i] & kFSEventStreamEventFlagMustScanSubDirs) { changes.file = changes.folders = relevant = true; continue; }
            const std::string_view reported_path = paths[i];
            const auto folder = std::ranges::find(real_folders, parent_path(reported_path));
            if (folder == real_folders.end()) continue; // from deeper below
            const std::string path = join_path(folders[(size_t)(folder - real_folders.begin())], file_name(reported_path));
            relevant = true;
            const bool exists = present(path);
            if (path == file && exists) changes.file = true;
            if (!file_name(path).starts_with('.')) changes.folders = true;
            if (!(flags[i] & kFSEventStreamEventFlagItemRenamed)) continue;
            if (!exists) moved_from = path; // the old name comes first
            else if (!moved_from.empty()) changes.moved.emplace_back(std::exchange(moved_from, {}), path);
        }
        if (relevant) (void)!write(wake[1], "", 1); // if the pipe is full, the event loop is awake anyway
    }
};

namespace {

std::string without_links(const std::string &directory) {
    char *resolved = realpath(directory.c_str(), nullptr);
    if (!resolved) return directory;
    std::string result(resolved);
    free(resolved);
    return result;
}

} // namespace

FileWatch::FileWatch() : native_(std::make_unique<Native>()) {}
FileWatch::~FileWatch() = default;
intptr_t FileWatch::handle() const { return native_->wake[0]; }

void FileWatch::watch(const std::string &file, std::vector<std::string> folders) {
    if (!file.empty()) folders.emplace_back(parent_path(file));
    std::ranges::sort(folders);
    folders.erase(std::ranges::unique(folders).begin(), folders.end());
    std::vector<std::string> real_folders;
    for (const std::string &folder : folders) real_folders.push_back(without_links(folder));
    bool same = false;
    {
        const std::lock_guard lock(native_->mutex);
        native_->file = file;
        same = folders == native_->folders && real_folders == native_->real_folders;
        native_->folders = folders;
        native_->real_folders = std::move(real_folders);
    }
    if (same) return;
    native_->stop();
    native_->start(folders);
}

FileWatch::Changes FileWatch::read() {
    char ignored[64];
    while (::read(native_->wake[0], ignored, sizeof(ignored)) > 0) {}
    const std::lock_guard lock(native_->mutex);
    return std::exchange(native_->changes, {});
}
