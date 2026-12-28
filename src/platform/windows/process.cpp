// See process.h. The output comes through a named pipe, because anonymous ones cannot be waited for.
#include "../process.h"
#include "win.h"

#include <atomic>

namespace {

constexpr size_t kMaxOutputBytes = 16u << 20; // the rest is read and dropped
constexpr DWORD kPipeBytes = 16384;

// Quoted so that the program's C library takes it apart into the same arguments again.
std::wstring command_line(const std::vector<std::string> &arguments) {
    std::wstring line;
    for (const std::string &argument : arguments) {
        if (!line.empty()) line += L' ';
        line += L'"';
        size_t backslashes = 0;
        for (const wchar_t c : wide(argument)) {
            if (c == L'\\') { backslashes++; continue; }
            line.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
            backslashes = 0;
            line += c;
        }
        line.append(backslashes * 2, L'\\');
        line += L'"';
    }
    return line;
}

// Only looks in PATH: left to itself, Windows prefers a git.exe that lies in the current folder.
std::wstring find_program(const std::string &name) {
    if (name.contains('/')) return native_path(name);
    std::wstring found(32768, L'\0');
    found.resize(SearchPathW(environment_variable(L"PATH").c_str(), wide(name).c_str(), L".exe", (DWORD)found.size(), found.data(), nullptr));
    return found;
}

} // namespace

struct Process::Native {
    Handle process, pipe, ready{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    OVERLAPPED reading{};
    char buffer[kPipeBytes];

    ~Native() { stop_reading(); } // a commit or copy still running is left to finish

    void stop_reading() {
        if (!pipe) return;
        DWORD ignored = 0;
        if (CancelIoEx(pipe.get(), &reading) || GetLastError() != ERROR_NOT_FOUND) GetOverlappedResult(pipe.get(), &reading, &ignored, TRUE); // the buffer is in use until then
        pipe = Handle();
    }
    bool read_more() { // false at the end of the output
        reading = {};
        reading.hEvent = ready.get();
        return ReadFile(pipe.get(), buffer, sizeof(buffer), nullptr, &reading) || GetLastError() == ERROR_IO_PENDING;
    }
};

Process::Process() : native_(std::make_unique<Native>()) {}
Process::~Process() = default;
bool Process::running() const { return (bool)native_->process; }
intptr_t Process::handle() const { return running() ? (intptr_t)native_->ready.get() : kNoHandle; }

bool Process::start(const std::string &directory, const std::vector<std::string> &arguments) {
    static std::atomic<int> pipes = 0;
    if (running() || arguments.empty()) return false;
    const std::wstring program = find_program(arguments[0]);
    const std::wstring name = L"\\\\.\\pipe\\marko-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(pipes++);
    Handle ours(CreateNamedPipeW(name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE, PIPE_TYPE_BYTE | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, kPipeBytes, 0, nullptr));
    SECURITY_ATTRIBUTES inherited{sizeof(inherited), nullptr, TRUE};
    const Handle theirs(CreateFileW(name.c_str(), GENERIC_WRITE, 0, &inherited, OPEN_EXISTING, 0, nullptr));
    const Handle nothing(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited, OPEN_EXISTING, 0, nullptr));
    if (program.empty() || !ours || !theirs) return false;

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nothing.get();
    startup.hStdOutput = startup.hStdError = theirs.get();
    PROCESS_INFORMATION started{};
    std::wstring line = command_line(arguments);
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, native_path(directory).c_str(), &startup, &started)) return false;
    CloseHandle(started.hThread);
    native_->process = Handle(started.hProcess);
    native_->pipe = std::move(ours);
    output_.clear();
    if (!native_->read_more()) SetEvent(native_->ready.get()); // `finished` finds out why
    return true;
}

bool Process::finished() {
    if (!running()) return false;
    while (true) {
        DWORD size = 0;
        const bool completed = GetOverlappedResult(native_->pipe.get(), &native_->reading, &size, FALSE);
        if (!completed && GetLastError() == ERROR_IO_INCOMPLETE) return false;
        if (completed && output_.size() < kMaxOutputBytes) output_.append(native_->buffer, size);
        if (!completed || !native_->read_more()) break;
    }
    native_->pipe = Handle();
    DWORD code = 1;
    WaitForSingleObject(native_->process.get(), INFINITE);
    GetExitCodeProcess(native_->process.get(), &code);
    exit_code_ = (int)code;
    native_->process = Handle();
    return true;
}

void wait_until_ready(Waitable &waitable) {
    waitable.ready = WaitForSingleObject((HANDLE)waitable.handle, INFINITE) == WAIT_OBJECT_0;
}
