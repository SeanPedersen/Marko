// See system.h.
#include "../system.h"
#include "../../paths.h"
#include "../posix/launch_system.h"

#import <Cocoa/Cocoa.h>

#include <climits>
#include <cstdio>
#include <cstdlib>

#include <mach-o/dyld.h>
#include <unistd.h>

namespace {

NSURL *address_of_file(const std::string &path) { return [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:NO relativeToURL:nil]; }

} // namespace

std::string home_directory() {
    @autoreleasepool { return NSHomeDirectory().fileSystemRepresentation; }
}

std::string state_directory() { return join_path(home_directory(), "Library/Application Support/marko"); }

bool uses_letter_paper() {
    constexpr CGFloat kBetweenA4AndLetter = 603; // points
    @autoreleasepool { return NSPrintInfo.sharedPrintInfo.paperSize.width > kBetweenA4AndLetter; }
}

void open_externally(const std::string &target) {
    @autoreleasepool {
        NSURL *address = is_absolute(target) ? address_of_file(target) : [NSURL URLWithString:@(target.c_str())];
        if (address) [NSWorkspace.sharedWorkspace openURL:address];
    }
}

void show_in_file_manager(const std::string &path) {
    @autoreleasepool { [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[address_of_file(path)]]; }
}

void report_failure(const std::string &message) { fprintf(stderr, "marko: %s\n", message.c_str()); }

std::string instance_path() {
    char directory[PATH_MAX];
    const size_t size = confstr(_CS_DARWIN_USER_TEMP_DIR, directory, sizeof(directory)); // a short path; those of sockets are limited to 103 bytes
    return size > 0 && size <= sizeof(directory) ? join_path(directory, "com.seanpedersen.marko") : std::string();
}

// The resolved path also lets AppKit find the bundle when Marko is started through a link in the PATH.
std::string program_path() {
    char path[PATH_MAX], resolved[PATH_MAX];
    uint32_t size = sizeof(path);
    return _NSGetExecutablePath(path, &size) == 0 && realpath(path, resolved) ? resolved : "";
}

// Programs opened from the Finder, the Dock or with `open` are children of launchd. They have to keep their process, and get their files in `openURLs`.
bool started_by_desktop() { return getppid() == 1; }

std::optional<int> start_platform(int, char **) { return {}; }
