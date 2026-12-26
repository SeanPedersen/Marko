// See file_ops.h.
#include "file_ops.h"
#include "file_store.h"
#include "paths.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

constexpr long kRenameat2 = 316; // system call number on x86-64; the bundled libc has no name for it
constexpr unsigned kRenameNoReplace = 1; // RENAME_NOREPLACE
constexpr int kMaxNameAttempts = 10000;

bool present(const std::string &path) { // also true for dangling symbolic links
    struct stat info {};
    return lstat(path.c_str(), &info) == 0;
}

// Returns 0 or an errno value.
int rename_without_replacing(const std::string &from, const std::string &to) {
    if (syscall(kRenameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), kRenameNoReplace) == 0) return 0;
    if (errno != EINVAL && errno != ENOSYS) return errno;
    if (present(to)) return EEXIST; // file systems without the flag
    return rename(from.c_str(), to.c_str()) == 0 ? 0 : errno;
}

std::string numbered(std::string_view stem, std::string_view extension, int number) {
    return std::string(stem) + (number > 1 ? " " + std::to_string(number) : "") + std::string(extension);
}

// The top directory of the file system that holds `path`.
std::string mount_point(std::string path) {
    struct stat here {}, above {};
    path = parent_path(path);
    while (path != "/" && stat(path.c_str(), &here) == 0 && stat(std::string(parent_path(path)).c_str(), &above) == 0 && here.st_dev == above.st_dev) path = parent_path(path);
    return path;
}

// Returns 0 or an errno value. `recorded` is the path written to the info file.
int move_to_trash(const std::string &path, const std::string &trash, const std::string &recorded) {
    std::error_code ec;
    for (const char *part : {"/files", "/info"}) fs::create_directories(trash + part, ec);
    if (ec) return ec.value();
    chmod(trash.c_str(), 0700);
    const std::string name(file_name(path)), stem(file_stem(name)), extension = name.substr(stem.size());
    char date[32];
    const time_t now = time(nullptr);
    tm local{};
    strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", localtime_r(&now, &local));
    for (int number = 1; number < kMaxNameAttempts; number++) {
        const std::string candidate = numbered(stem, extension, number), info = trash + "/info/" + candidate + ".trashinfo";
        const int fd = open(info.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600); // reserves the name
        if (fd < 0 && errno == EEXIST) continue;
        if (fd < 0) return errno;
        const std::string content = "[Trash Info]\nPath=" + percent_encoded(recorded) + "\nDeletionDate=" + date + "\n";
        const bool written = write(fd, content.data(), content.size()) == (ssize_t)content.size();
        const int failure = close(fd) != 0 || !written ? EIO : rename_without_replacing(path, trash + "/files/" + candidate);
        if (failure) unlink(info.c_str());
        if (failure == EEXIST) continue;
        return failure;
    }
    return EEXIST;
}

} // namespace

bool create_file(const std::string &path, std::string &error) {
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd >= 0) { close(fd); return true; }
    error = errno == EEXIST ? "\"" + std::string(file_name(path)) + "\" already exists" : std::string("Cannot create the file: ") + strerror(errno);
    return false;
}

bool rename_file(const std::string &from, const std::string &to, std::string &error) {
    const int failure = rename_without_replacing(from, to);
    if (failure) error = failure == EEXIST ? "\"" + std::string(file_name(to)) + "\" already exists" : std::string("Cannot rename: ") + strerror(failure);
    return !failure;
}

bool trash_file(const std::string &path, std::string &error) {
    int failure = move_to_trash(path, xdg_directory("XDG_DATA_HOME", ".local/share") + "/Trash", path);
    if (failure == EXDEV) { // other file systems have their own trash, with paths relative to it
        const std::string top = mount_point(path);
        failure = move_to_trash(path, join_path(top, ".Trash-" + std::to_string(getuid())), path.substr(top == "/" ? 1 : top.size() + 1));
    }
    if (failure) error = std::string("Cannot move to trash: ") + strerror(failure);
    return !failure;
}

std::string free_name(const std::string &directory, std::string_view stem, std::string_view extension) {
    for (int number = 1; number < kMaxNameAttempts; number++) if (std::string name = numbered(stem, extension, number); !present(join_path(directory, name))) return name;
    return numbered(stem, extension, kMaxNameAttempts);
}

std::vector<Transfer> plan_paste(const std::vector<std::string> &sources, const std::string &directory, bool move) {
    std::vector<Transfer> plan;
    const auto taken = [&](const std::string &target) { return present(target) || std::ranges::any_of(plan, [&](const Transfer &t) { return t.target == target; }); };
    for (const std::string &source : sources) {
        if (!present(source) || is_inside(directory, source) || (move && parent_path(source) == directory)) continue; // gone, into itself, already there
        const std::string name(file_name(source));
        std::error_code ec;
        const std::string stem(fs::is_directory(source, ec) ? std::string_view(name) : file_stem(name)), extension = name.substr(stem.size());
        std::string target = join_path(directory, name);
        for (int number = 1; taken(target); number++) target = join_path(directory, numbered(stem + " copy", extension, number));
        plan.push_back({source, target, move});
    }
    return plan;
}

std::vector<std::string> transfer_command(const std::vector<Transfer> &transfers) {
    std::vector<std::string> command{"sh", "-c",
        "failed=0; while [ $# -gt 2 ]; do if [ \"$1\" = move ]; then mv -nT -- \"$2\" \"$3\"; else cp -anT -- \"$2\" \"$3\"; fi || failed=1; shift 3; done; exit $failed", "sh"};
    for (const Transfer &t : transfers) command.insert(command.end(), {t.move ? "move" : "copy", t.source, t.target});
    return command;
}
