// See files.h.
#include "../files.h"
#include "../../paths.h"
#include "../../text.h"

#import <Foundation/Foundation.h>

#include <cerrno>
#include <cstdio>

#include <sys/stat.h>

namespace {

std::error_code last_error() { return {errno, std::generic_category()}; }

bool is_same_file(const std::string &a, const std::string &b) {
    struct stat first {}, second {};
    return lstat(a.c_str(), &first) == 0 && lstat(b.c_str(), &second) == 0 && first.st_dev == second.st_dev && first.st_ino == second.st_ino;
}

} // namespace

std::error_code rename_without_replacing(const std::string &from, const std::string &to) {
    if (renamex_np(from.c_str(), to.c_str(), RENAME_EXCL) == 0) return {};
    if (errno == EEXIST && equal_ignoring_ascii_case(from, to) && is_same_file(from, to)) return rename(from.c_str(), to.c_str()) == 0 ? std::error_code{} : last_error(); // only upper and lower case differ
    if (errno != ENOTSUP && errno != EINVAL) return last_error();
    if (present(to)) return std::make_error_code(std::errc::file_exists); // file systems without the flag
    return rename(from.c_str(), to.c_str()) == 0 ? std::error_code{} : last_error();
}

std::error_code move_to_trash(const std::string &path) {
    @autoreleasepool {
        NSError *error = nil;
        NSURL *address = [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:NO relativeToURL:nil];
        if ([NSFileManager.defaultManager trashItemAtURL:address resultingItemURL:nil error:&error]) return {};
        NSError *cause = error.userInfo[NSUnderlyingErrorKey];
        if ([cause.domain isEqualToString:NSPOSIXErrorDomain]) return {(int)cause.code, std::generic_category()};
        return std::make_error_code(std::errc::io_error);
    }
}

// Unlike on Linux, mv and cp cannot be told that the target is not a folder to put things into, so it must not exist.
std::vector<std::string> transfer_command(const std::vector<Transfer> &transfers) {
    std::vector<std::string> command{"/bin/sh", "-c",
        "failed=0; while [ $# -gt 2 ]; do if [ -e \"$3\" ] || [ -L \"$3\" ]; then failed=1; elif [ \"$1\" = move ]; then /bin/mv -n -- \"$2\" \"$3\" || failed=1; else /bin/cp -pPR -- \"$2\" \"$3\" || failed=1; fi; shift 3; done; exit $failed", "sh"};
    for (const Transfer &t : transfers) command.insert(command.end(), {t.move ? "move" : "copy", t.source, t.target});
    return command;
}
