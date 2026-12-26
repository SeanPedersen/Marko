// See files.h. Replacing writes a temporary file next to the target and renames it, so a crash never leaves half a file.
#include "../files.h"

#include <cerrno>
#include <cstdio>

#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <copyfile.h>
#endif

namespace {

constexpr mode_t kNewFileMode = 0644;

std::error_code last_error() { return {errno, std::generic_category()}; }

bool write_all(int fd, std::string_view bytes) {
    while (!bytes.empty()) {
        const ssize_t n = write(fd, bytes.data(), bytes.size());
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        bytes.remove_prefix((size_t)n);
    }
    return true;
}

// Finder tags and access lists belong to the file that is replaced, so they are carried over where possible.
void copy_attributes([[maybe_unused]] const std::string &from, [[maybe_unused]] int to) {
#ifdef __APPLE__
    const int source = open(from.c_str(), O_RDONLY | O_CLOEXEC);
    if (source < 0) return;
    fcopyfile(source, to, nullptr, COPYFILE_ACL | COPYFILE_XATTR);
    close(source);
#endif
}

} // namespace

bool present(const std::string &path) {
    struct stat info {};
    return lstat(path.c_str(), &info) == 0;
}

std::error_code create_empty_file(const std::string &path) {
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, kNewFileMode);
    if (fd < 0) return last_error();
    close(fd);
    return {};
}

std::error_code replace_file(const std::string &path, std::string_view bytes) {
    struct stat existing {};
    const bool replaces = stat(path.c_str(), &existing) == 0;
    std::string temporary = path + ".XXXXXX";
    const int fd = mkstemp(temporary.data());
    if (fd < 0) return last_error();
    if (replaces) copy_attributes(path, fd);
    bool ok = write_all(fd, bytes) && fchmod(fd, replaces ? existing.st_mode & 07777 : kNewFileMode) == 0 && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    ok = ok && rename(temporary.c_str(), path.c_str()) == 0;
    if (ok) return {};
    const std::error_code error = last_error();
    unlink(temporary.c_str());
    return error;
}
