// See process.h.
#include "../process.h"
#include "detached.h"

#include <cerrno>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace {

constexpr size_t kMaxOutputBytes = 16u << 20; // the rest is read and dropped

std::vector<char *> argument_pointers(const std::vector<std::string> &arguments) {
    std::vector<char *> pointers;
    for (const std::string &a : arguments) pointers.push_back(const_cast<char *>(a.c_str()));
    pointers.push_back(nullptr);
    return pointers;
}

// macOS has no pipe2.
bool open_pipe(int (&ends)[2]) {
    if (pipe(ends) != 0) return false;
    for (const int end : ends) fcntl(end, F_SETFD, FD_CLOEXEC);
    return true;
}

} // namespace

struct Process::Native {
    pid_t pid = 0;
    int fd = -1;
    ~Native() { if (fd >= 0) close(fd); } // a commit or copy still running is left to finish
};

Process::Process() : native_(std::make_unique<Native>()) {}
Process::~Process() = default;
bool Process::running() const { return native_->pid > 0; }
intptr_t Process::handle() const { return native_->fd; }

bool Process::start(const std::string &directory, const std::vector<std::string> &arguments) {
    int ends[2];
    if (running() || arguments.empty() || !open_pipe(ends)) return false;
    // `cd` in a shell instead of posix_spawn_file_actions_addchdir_np, which not every libc has.
    std::vector<std::string> command{"/bin/sh", "-c", "cd -- \"$0\" && exec \"$@\"", directory};
    command.insert(command.end(), arguments.begin(), arguments.end());
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDERR_FILENO);
    const int failed = posix_spawn(&native_->pid, "/bin/sh", &actions, nullptr, argument_pointers(command).data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    close(ends[1]);
    if (failed) { close(ends[0]); native_->pid = 0; return false; }
    native_->fd = ends[0];
    fcntl(native_->fd, F_SETFL, O_NONBLOCK);
    output_.clear();
    return true;
}

bool Process::finished() {
    if (!running()) return false;
    char buffer[16384];
    while (true) {
        const ssize_t n = read(native_->fd, buffer, sizeof(buffer));
        if (n > 0) { if (output_.size() < kMaxOutputBytes) output_.append(buffer, (size_t)n); continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) return false;
        break;
    }
    close(native_->fd);
    int status = 0;
    while (waitpid(native_->pid, &status, 0) < 0 && errno == EINTR) {}
    exit_code_ = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    native_->pid = 0;
    native_->fd = -1;
    return true;
}

void wait_until_ready(Waitable &waitable) {
    pollfd input{(int)waitable.handle, POLLIN, 0};
    waitable.ready = poll(&input, 1, -1) > 0;
}

// An intermediate shell starts the program, so no zombie is left behind.
void run_detached(const std::vector<std::string> &arguments) {
    std::vector<std::string> command{"/bin/sh", "-c", "\"$@\" >/dev/null 2>&1 </dev/null &", "sh"};
    command.insert(command.end(), arguments.begin(), arguments.end());
    pid_t pid = 0;
    if (posix_spawn(&pid, "/bin/sh", nullptr, nullptr, argument_pointers(command).data(), environ) == 0) waitpid(pid, nullptr, 0);
}
