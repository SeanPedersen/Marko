// See system.h.
#include "../system.h"
#include "../../paths.h"

#import <Cocoa/Cocoa.h>

#include <cstdio>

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

std::optional<int> start_platform(int, char **) { return {}; }
