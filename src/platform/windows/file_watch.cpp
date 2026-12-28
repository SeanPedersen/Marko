// See file_watch.h. Windows reports changes by calling back into this thread while it waits in Window::wait.
#include "../file_watch.h"
#include "../../paths.h"
#include "../../text.h"
#include "win.h"

#include <algorithm>
#include <utility>

const int FileWatch::kSettleMs = 100; // unlike Linux, Windows does not tell when a program has finished writing

namespace {

struct Pending {
    Handle ready{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    std::string file;
    FileWatch::Changes changes;
};

class Directory {
public:
    Directory(std::string path, std::shared_ptr<Pending> pending) : path_(std::move(path)), pending_(std::move(pending)),
        handle_(CreateFileW(native_path(path_).c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr)) {}

    const std::string &path() const { return path_; }
    bool watching() const { return watching_; }

    void watch() {
        constexpr DWORD kEvents = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE;
        overlapped_ = {};
        overlapped_.hEvent = this; // free for our use together with a completion routine
        watching_ = handle_ && !stopped_ && ReadDirectoryChangesW(handle_.get(), buffer_, sizeof(buffer_), FALSE, kEvents, nullptr, &overlapped_, completed);
    }

    // The buffer is in use until Windows has confirmed the end, so the object then deletes itself.
    static void stop(std::unique_ptr<Directory> directory) {
        directory->stopped_ = true;
        if (!directory->watching_) return;
        CancelIo(directory->handle_.get());
        directory.release();
    }

private:
    static void CALLBACK completed(DWORD error, DWORD size, OVERLAPPED *overlapped) {
        auto *directory = static_cast<Directory *>(overlapped->hEvent);
        directory->watching_ = false;
        if (directory->stopped_) { delete directory; return; }
        if (error) return; // the folder is gone
        directory->collect(size);
        directory->watch();
    }

    void collect(DWORD size) {
        FileWatch::Changes &changes = pending_->changes;
        SetEvent(pending_->ready.get());
        if (size == 0) { changes.file = changes.folders = true; return; } // too many to list
        std::string moved_from;
        for (const char *at = reinterpret_cast<const char *>(buffer_);;) {
            const auto &entry = *reinterpret_cast<const FILE_NOTIFY_INFORMATION *>(at);
            const std::string name = narrow({entry.FileName, entry.FileNameLength / sizeof(wchar_t)}), path = join_path(path_, name);
            const bool gone = entry.Action == FILE_ACTION_REMOVED || entry.Action == FILE_ACTION_RENAMED_OLD_NAME;
            if (!gone && equal_ignoring_ascii_case(path, pending_->file)) changes.file = true;
            if (!name.starts_with('.')) changes.folders = true;
            if (entry.Action == FILE_ACTION_RENAMED_OLD_NAME) moved_from = path;
            if (entry.Action == FILE_ACTION_RENAMED_NEW_NAME && !moved_from.empty()) changes.moved.emplace_back(std::move(moved_from), path);
            if (!entry.NextEntryOffset) break;
            at += entry.NextEntryOffset;
        }
    }

    std::string path_;
    std::shared_ptr<Pending> pending_;
    Handle handle_;
    OVERLAPPED overlapped_{};
    bool watching_ = false, stopped_ = false;
    alignas(DWORD) unsigned char buffer_[4096];
};

} // namespace

struct FileWatch::Native {
    std::shared_ptr<Pending> pending = std::make_shared<Pending>();
    std::vector<std::unique_ptr<Directory>> directories;

    ~Native() {
        for (auto &directory : directories) Directory::stop(std::move(directory));
        SleepEx(0, TRUE); // lets them delete themselves
    }
};

FileWatch::FileWatch() : native_(std::make_unique<Native>()) {}
FileWatch::~FileWatch() = default;
intptr_t FileWatch::handle() const { return (intptr_t)native_->pending->ready.get(); }

void FileWatch::watch(const std::string &file, std::vector<std::string> folders) {
    native_->pending->file = file;
    if (!file.empty()) folders.emplace_back(parent_path(file));
    std::erase_if(native_->directories, [&](auto &known) {
        if (known->watching() && std::ranges::contains(folders, known->path())) return false;
        Directory::stop(std::move(known));
        return true;
    });
    for (std::string &folder : folders) {
        if (std::ranges::any_of(native_->directories, [&](const auto &known) { return known->path() == folder; })) continue;
        native_->directories.push_back(std::make_unique<Directory>(std::move(folder), native_->pending));
        native_->directories.back()->watch();
    }
}

FileWatch::Changes FileWatch::read() {
    ResetEvent(native_->pending->ready.get());
    return std::exchange(native_->pending->changes, {});
}
