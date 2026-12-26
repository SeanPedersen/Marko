// See system.h.
#include "../system.h"
#include "../../paths.h"
#include "transfer.h"
#include "win.h"

#include <cstdio>
#include <cstring>

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>

std::string home_directory() {
    const std::wstring home = environment_variable(L"USERPROFILE");
    return home.empty() ? "C:/" : portable_path(home);
}

std::string state_directory() {
    const std::wstring local = environment_variable(L"LOCALAPPDATA");
    return join_path(local.empty() ? home_directory() : portable_path(local), "marko");
}

bool uses_letter_paper() {
    wchar_t size[4] = {};
    return GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IPAPERSIZE, size, (int)std::size(size)) && wcscmp(size, L"1") == 0;
}

void open_externally(const std::string &target) {
    const std::wstring what = is_absolute(target) ? native_path(target) : wide(target);
    ShellExecuteW(nullptr, L"open", what.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void show_in_file_manager(const std::string &path) {
    PIDLIST_ABSOLUTE item = nullptr;
    if (FAILED(SHParseDisplayName(native_path(path).c_str(), nullptr, &item, 0, nullptr))) return;
    SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    CoTaskMemFree(item);
}

// Programs with a window have no console of their own; one started from a terminal answers there.
void report_failure(const std::string &message) {
    if (GetFileType(GetStdHandle(STD_ERROR_HANDLE)) != FILE_TYPE_UNKNOWN) { fprintf(stderr, "marko: %s\n", message.c_str()); return; }
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        const std::wstring line = L"\nmarko: " + wide(message) + L"\n";
        const Handle console(CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
        DWORD written = 0;
        if (WriteConsoleW(console.get(), line.data(), (DWORD)line.size(), &written, nullptr)) return;
    }
    MessageBoxW(nullptr, wide(message).c_str(), L"marko", MB_OK | MB_ICONERROR);
}

std::optional<int> start_platform(int argc, char **argv) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE); // for the shell functions
    if (argc < 2 || strcmp(argv[1], kTransferOption) != 0) return {};
    return run_transfers({argv + 2, (size_t)argc - 2});
}
