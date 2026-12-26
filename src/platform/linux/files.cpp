// See files.h. The trash follows the freedesktop.org specification, so file managers can restore from it.
#include "../files.h"
#include "../../paths.h"
#include "xdg.h"

#include <cerrno>
#include <cstdio>
#include <ctime>
#include <filesystem>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

constexpr long kRenameat2 = 316; // system call number on x86-64; the bundled libc has no name for it
constexpr unsigned kRenameNoReplace = 1; // RENAME_NOREPLACE

std::error_code last_error() { return {errno, std::generic_category()}; }

// The top directory of the file system that holds `path`.
std::string mount_point(std::string path) {
    struct stat here {}, above {};
    path = parent_path(path);
    while (path != "/" && stat(path.c_str(), &here) == 0 && stat(std::string(parent_path(path)).c_str(), &above) == 0 && here.st_dev == above.st_dev) path = parent_path(path);
    return path;
}

// `recorded` is the path written to the info file.
std::error_code move_into_trash(const std::string &path, const std::string &trash, const std::string &recorded) {
    std::error_code ec;
    for (const char *part : {"/files", "/info"}) fs::create_directories(trash + part, ec);
    if (ec) return ec;
    chmod(trash.c_str(), 0700);
    const std::string name(file_name(path)), stem(file_stem(name)), extension = name.substr(stem.size());
    char date[32];
    const time_t now = time(nullptr);
    tm local{};
    strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", localtime_r(&now, &local));
    for (int number = 1; number < kMaxNameAttempts; number++) {
        const std::string candidate = numbered_name(stem, extension, number), info = trash + "/info/" + candidate + ".trashinfo";
        const int fd = open(info.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600); // reserves the name
        if (fd < 0 && errno == EEXIST) continue;
        if (fd < 0) return last_error();
        const std::string content = "[Trash Info]\nPath=" + percent_encoded(recorded) + "\nDeletionDate=" + date + "\n";
        const bool written = write(fd, content.data(), content.size()) == (ssize_t)content.size();
        const std::error_code failure = close(fd) != 0 || !written ? std::make_error_code(std::errc::io_error) : rename_without_replacing(path, trash + "/files/" + candidate);
        if (failure) unlink(info.c_str());
        if (failure == std::errc::file_exists) continue;
        return failure;
    }
    return std::make_error_code(std::errc::file_exists);
}

} // namespace

std::error_code rename_without_replacing(const std::string &from, const std::string &to) {
    if (syscall(kRenameat2, AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), kRenameNoReplace) == 0) return {};
    if (errno != EINVAL && errno != ENOSYS) return last_error();
    if (present(to)) return std::make_error_code(std::errc::file_exists); // file systems without the flag
    return rename(from.c_str(), to.c_str()) == 0 ? std::error_code{} : last_error();
}

std::error_code move_to_trash(const std::string &path) {
    const std::error_code failure = move_into_trash(path, xdg_directory("XDG_DATA_HOME", ".local/share") + "/Trash", path);
    if (failure != std::errc::cross_device_link) return failure;
    const std::string top = mount_point(path); // other file systems have their own trash, with paths relative to it
    return move_into_trash(path, join_path(top, ".Trash-" + std::to_string(getuid())), path.substr(top == "/" ? 1 : top.size() + 1));
}

std::vector<std::string> transfer_command(const std::vector<Transfer> &transfers) {
    std::vector<std::string> command{"sh", "-c",
        "failed=0; while [ $# -gt 2 ]; do if [ \"$1\" = move ]; then mv -nT -- \"$2\" \"$3\"; else cp -anT -- \"$2\" \"$3\"; fi || failed=1; shift 3; done; exit $failed", "sh"};
    for (const Transfer &t : transfers) command.insert(command.end(), {t.move ? "move" : "copy", t.source, t.target});
    return command;
}
