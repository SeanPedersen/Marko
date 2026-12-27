// See system.h.
#include "../system.h"
#include "../../paths.h"
#include "../posix/detached.h"
#include "../posix/launch_system.h"
#include "wayland.h"
#include "xdg.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>

std::string xdg_directory(const char *variable, std::string_view fallback_below_home) {
    const char *value = getenv(variable);
    return value && *value == '/' ? value : join_path(home_directory(), fallback_below_home);
}

std::string home_directory() {
    const char *home = getenv("HOME");
    return home && *home ? home : "/";
}

std::string state_directory() { return xdg_directory("XDG_STATE_HOME", ".local/state") + "/marko"; }

bool uses_letter_paper() {
    constexpr std::string_view kCountries[] = {"US", "CA", "MX", "PH", "CL", "CO", "VE", "CR", "GT", "PR"};
    const char *locale = nullptr;
    for (const char *name : {"LC_ALL", "LC_PAPER", "LANG"}) if (!locale || !*locale) locale = getenv(name);
    const std::string_view text = locale ? locale : "";
    const size_t country = text.find('_');
    return country != text.npos && std::ranges::contains(kCountries, text.substr(country + 1, 2));
}

void open_externally(const std::string &target) { run_detached({"xdg-open", target}); }

// Asks the file manager to select the file; without one that can, the folder is opened.
void show_in_file_manager(const std::string &path) {
    std::string uri = "file://" + percent_encoded(path); // free of commas, which would separate list items
    run_detached({"sh", "-c", "dbus-send --session --print-reply --dest=org.freedesktop.FileManager1 /org/freedesktop/FileManager1 org.freedesktop.FileManager1.ShowItems \"array:string:$1\" string: || xdg-open \"$2\"", "sh",
                  std::move(uri), std::string(parent_path(path))});
}

void report_failure(const std::string &message) { fprintf(stderr, "marko: %s\n", message.c_str()); }

// One for each desktop session, because a window cannot move to another one.
std::string instance_path() {
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (!runtime || *runtime != '/') return {};
    return join_path(runtime, "marko-" + std::string(file_name(wayland_socket_path())));
}

std::string program_path() {
    std::error_code ec;
    return std::filesystem::read_symlink("/proc/self/exe", ec).string();
}

bool started_by_desktop() { return false; }

std::optional<int> start_platform(int, char **) { return {}; }
