// See files.h.
#include "../files.h"
#include "transfer.h"
#include "win.h"

#include <shellapi.h>

namespace {

constexpr int kMaxTemporaryNames = 100;

bool write_all(HANDLE file, std::string_view bytes) { // at most 64 MiB, so one call can take all
    DWORD written = 0;
    return WriteFile(file, bytes.data(), (DWORD)bytes.size(), &written, nullptr) && written == bytes.size() && FlushFileBuffers(file);
}

std::wstring listed(const std::string &path) { return native_path(path) + L'\0'; } // the shell takes lists that end with an empty string

std::error_code shell_operation(UINT what, const std::string &from, const std::string &to, FILEOP_FLAGS flags) {
    const std::wstring source = listed(from), target = listed(to);
    SHFILEOPSTRUCTW operation{};
    operation.wFunc = what;
    operation.pFrom = source.c_str();
    operation.pTo = to.empty() ? nullptr : target.c_str();
    operation.fFlags = flags;
    if (const int failure = SHFileOperationW(&operation)) return windows_error((DWORD)failure);
    return operation.fAnyOperationsAborted ? std::make_error_code(std::errc::operation_canceled) : std::error_code{};
}

} // namespace

bool present(const std::string &path) { return GetFileAttributesW(native_path(path).c_str()) != INVALID_FILE_ATTRIBUTES; }

std::error_code create_empty_file(const std::string &path) {
    const Handle file(CreateFileW(native_path(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    return file ? std::error_code{} : last_windows_error();
}

std::error_code rename_without_replacing(const std::string &from, const std::string &to) {
    return MoveFileExW(native_path(from).c_str(), native_path(to).c_str(), 0) ? std::error_code{} : last_windows_error();
}

// ReplaceFile keeps the access rights and other attributes; file systems that lack it get a plain rename.
std::error_code replace_file(const std::string &path, std::string_view bytes) {
    const std::wstring target = native_path(path);
    std::wstring temporary;
    Handle file;
    for (int i = 0; i < kMaxTemporaryNames && !file; i++) {
        temporary = target + L"." + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(i) + L".tmp";
        file = Handle(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!file && GetLastError() != ERROR_FILE_EXISTS) break;
    }
    if (!file) return last_windows_error();
    const bool written = write_all(file.get(), bytes);
    std::error_code error = written ? std::error_code{} : last_windows_error();
    file = Handle();
    if (written && present(path) && ReplaceFileW(target.c_str(), temporary.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, nullptr, nullptr)) return {};
    if (written && MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return {};
    if (written) error = last_windows_error();
    DeleteFileW(temporary.c_str());
    return error;
}

// Windows asks before it deletes something for good because the drive has no recycle bin.
std::error_code move_to_trash(const std::string &path) {
    return shell_operation(FO_DELETE, path, "", FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_SILENT);
}

// There is no command that does this safely, so marko starts itself; see run_transfers.
std::vector<std::string> transfer_command(const std::vector<Transfer> &transfers) {
    std::wstring program(MAX_PATH, L'\0');
    for (DWORD length = 0; (length = GetModuleFileNameW(nullptr, program.data(), (DWORD)program.size())) == program.size();) program.resize(program.size() * 2);
    program.resize(wcslen(program.c_str()));
    std::vector<std::string> command{portable_path(program), kTransferOption};
    for (const Transfer &t : transfers) command.insert(command.end(), {t.move ? "move" : "copy", t.source, t.target});
    return command;
}

int run_transfers(std::span<char *const> arguments) {
    bool failed = false;
    for (; arguments.size() >= 3; arguments = arguments.subspan(3)) {
        const std::string source = arguments[1], target = arguments[2];
        const UINT what = std::string_view(arguments[0]) == "move" ? FO_MOVE : FO_COPY;
        failed |= present(target) || shell_operation(what, source, target, FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR | FOF_NOERRORUI | FOF_SILENT);
    }
    return failed;
}
