// See launch.h. A mutex tells which Marko is the running one; its window takes requests as WM_COPYDATA messages.
#include "../launch.h"
#include "win.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace {

constexpr const wchar_t *kStartedVariable = L"MARKO_STARTED"; // set for the process that `leave_terminal` starts: the event it reports with
constexpr const wchar_t *kInstanceName = L"Local\\marko-instance"; // one for each desktop session

Handle started_event;

std::vector<HANDLE> output_streams() {
    std::vector<HANDLE> streams;
    for (const DWORD name : {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE}) {
        const HANDLE stream = GetStdHandle(name);
        if (stream && stream != INVALID_HANDLE_VALUE && GetFileType(stream) != FILE_TYPE_UNKNOWN && std::ranges::find(streams, stream) == streams.end()) streams.push_back(stream);
    }
    return streams;
}

// Starts this program again with the same command line. It inherits nothing but `handles`, so nobody waits for anything else to be closed.
Handle start_again(std::vector<HANDLE> handles) {
    std::wstring program(32768, L'\0');
    program.resize(GetModuleFileNameW(nullptr, program.data(), (DWORD)program.size()));
    for (const HANDLE handle : handles) SetHandleInformation(handle, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<std::byte> memory(size);
    const auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory.data());
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &size)) return {};
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.StartupInfo.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.StartupInfo.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION started{};
    std::wstring line = GetCommandLineW();
    const bool ok = UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles.data(), handles.size() * sizeof(HANDLE), nullptr, nullptr)
        && CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &started);
    DeleteProcThreadAttributeList(attributes);
    if (!ok) return {};
    CloseHandle(started.hThread);
    AllowSetForegroundWindow(started.dwProcessId);
    return Handle(started.hProcess);
}

} // namespace

// ---- Giving the terminal back ----

// The Windows shells do not wait for programs with a window, but others do, such as Git Bash. Those hand over streams, which tells them apart.
std::optional<int> leave_terminal(char **) {
    if (const std::wstring event = environment_variable(kStartedVariable); !event.empty()) {
        SetEnvironmentVariableW(kStartedVariable, nullptr);
        started_event = Handle(reinterpret_cast<HANDLE>((ULONG_PTR)_wcstoui64(event.c_str(), nullptr, 10)));
        SetHandleInformation(started_event.get(), HANDLE_FLAG_INHERIT, 0);
        return {};
    }
    std::vector<HANDLE> inherited = output_streams();
    if (inherited.empty()) return {};
    const Handle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event) return {};
    inherited.push_back(event.get());
    SetEnvironmentVariableW(kStartedVariable, std::to_wstring(reinterpret_cast<ULONG_PTR>(event.get())).c_str());
    const Handle process = start_again(std::move(inherited));
    SetEnvironmentVariableW(kStartedVariable, nullptr);
    if (!process) return {}; // then it stays in the foreground
    const std::array<HANDLE, 2> either{event.get(), process.get()};
    if (WaitForMultipleObjects((DWORD)either.size(), either.data(), FALSE, INFINITE) == WAIT_OBJECT_0) return 0;
    DWORD code = 1;
    GetExitCodeProcess(process.get(), &code);
    return (int)code;
}

// Closing the streams matters: a pipe stays open for its reader as long as anybody holds it.
void report_started() {
    if (!started_event) return;
    for (const HANDLE stream : output_streams()) CloseHandle(stream);
    for (const DWORD name : {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE}) SetStdHandle(name, nullptr);
    SetEvent(started_event.get());
    started_event = Handle();
}

// ---- One Marko per desktop ----

Instance::~Instance() { if (lock_ != kNoHandle) CloseHandle((HANDLE)lock_); }

// Without an answer this Marko opens a window of its own, so one that hangs is not in the way.
bool Instance::hand_over(const OpenRequest &request) {
    constexpr int kAttempts = 40;
    constexpr DWORD kRetryDelayMs = 25;
    constexpr UINT kAnswerTimeoutMs = 3000;
    Handle mutex(CreateMutexW(nullptr, FALSE, kInstanceName));
    if (!mutex) return false;
    for (int attempt = 0; attempt < kAttempts; attempt++) {
        const DWORD owned = WaitForSingleObject(mutex.get(), attempt == 0 ? 0 : kRetryDelayMs);
        if (owned == WAIT_OBJECT_0 || owned == WAIT_ABANDONED) {
            lock_ = (intptr_t)mutex.release();
            return false;
        }
        const HWND window = FindWindowW(kWindowClass, nullptr);
        if (!window) continue; // the other one is just starting or ending
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        AllowSetForegroundWindow(process);
        COPYDATASTRUCT data{kOpenRequest, (DWORD)request.path.size(), const_cast<char *>(request.path.data())};
        DWORD_PTR taken = FALSE;
        if (SendMessageTimeoutW(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, kAnswerTimeoutMs, &taken) && taken) return true;
        if (IsWindow(window)) return false;
    }
    return false;
}

std::optional<OpenRequest> Instance::next_request() { return {}; }

std::string take_activation_token() { return {}; }
