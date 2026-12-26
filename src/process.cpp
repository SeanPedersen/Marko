// See process.h.
#include "process.h"

#include <cerrno>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

constexpr size_t kMaxOutputBytes = 16u << 20; // the rest is read and dropped

std::vector<char *> argument_pointers(const std::vector<std::string> &arguments) {
    std::vector<char *> pointers;
    for (const std::string &a : arguments) pointers.push_back(const_cast<char *>(a.c_str()));
    pointers.push_back(nullptr);
    return pointers;
}

} // namespace

Process::~Process() {
    if (fd_ >= 0) close(fd_); // a commit or copy still running is left to finish
}

bool Process::start(const std::string &directory, const std::vector<std::string> &arguments) {
    int ends[2];
    if (running() || arguments.empty() || pipe2(ends, O_CLOEXEC) != 0) return false;
    // `cd` in a shell instead of posix_spawn_file_actions_addchdir_np, which not every libc has.
    std::vector<std::string> command{"/bin/sh", "-c", "cd -- \"$0\" && exec \"$@\"", directory};
    command.insert(command.end(), arguments.begin(), arguments.end());
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDERR_FILENO);
    const int failed = posix_spawn(&pid_, "/bin/sh", &actions, nullptr, argument_pointers(command).data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    close(ends[1]);
    if (failed) { close(ends[0]); pid_ = 0; return false; }
    fd_ = ends[0];
    fcntl(fd_, F_SETFL, O_NONBLOCK);
    output_.clear();
    return true;
}

bool Process::finished() {
    if (!running()) return false;
    char buffer[16384];
    while (true) {
        const ssize_t n = read(fd_, buffer, sizeof(buffer));
        if (n > 0) { if (output_.size() < kMaxOutputBytes) output_.append(buffer, (size_t)n); continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) return false;
        break;
    }
    close(fd_);
    int status = 0;
    while (waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
    exit_code_ = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    pid_ = 0;
    fd_ = -1;
    return true;
}

// An intermediate shell starts the program, so no zombie is left behind.
void run_detached(const std::vector<std::string> &arguments) {
    std::vector<std::string> command{"/bin/sh", "-c", "\"$@\" >/dev/null 2>&1 </dev/null &", "sh"};
    command.insert(command.end(), arguments.begin(), arguments.end());
    pid_t pid = 0;
    if (posix_spawn(&pid, "/bin/sh", nullptr, nullptr, argument_pointers(command).data(), environ) == 0) waitpid(pid, nullptr, 0);
}
