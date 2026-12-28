// See launch.h. A lock tells which Marko is the running one; a socket next to it takes requests: the token, a zero byte and the path.
#include "../launch.h"
#include "launch_system.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace {

constexpr size_t kMaxRequestBytes = 16384;
constexpr char kTaken = 1, kStarted = 1;
constexpr const char *kBackgroundVariable = "MARKO_BACKGROUND"; // set for the process that `leave_terminal` starts
constexpr int kStartedFd = 3;                                   // where that process reports to

bool in_background = false;

class File { // closes it
public:
    explicit File(int fd) : fd_(fd) { if (fd_ >= 0) fcntl(fd_, F_SETFD, FD_CLOEXEC); } // macOS cannot do this while opening sockets and pipes
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    ~File() { close_now(); }
    int get() const { return fd_; }
    int release() { const int fd = fd_; fd_ = -1; return fd; }
    void close_now() { if (fd_ >= 0) close(release()); }

private:
    int fd_;
};

bool wait_for_input(int fd, int timeout_ms) {
    pollfd input{fd, POLLIN, 0};
    int ready;
    do ready = poll(&input, 1, timeout_ms); while (ready < 0 && errno == EINTR);
    return ready > 0;
}

std::optional<sockaddr_un> socket_address(const std::string &path) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path)) return {};
    memcpy(address.sun_path, path.data(), path.size());
    return address;
}

bool send_all(int fd, std::string_view data) {
    while (!data.empty()) {
        const ssize_t size = write(fd, data.data(), data.size());
        if (size < 0 && errno == EINTR) continue;
        if (size <= 0) return false;
        data.remove_prefix((size_t)size);
    }
    return true;
}

enum class Answer { Taken, Gone, None }; // Gone: the other Marko is just starting or ending

Answer ask(const sockaddr_un &address, const OpenRequest &request) {
    constexpr int kAnswerTimeoutMs = 3000;
    const File caller(socket(AF_UNIX, SOCK_STREAM, 0));
    if (caller.get() < 0) return Answer::None;
    if (connect(caller.get(), reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) return errno == ECONNREFUSED || errno == ENOENT ? Answer::Gone : Answer::None;
    if (!send_all(caller.get(), request.activation_token + '\0' + request.path) || shutdown(caller.get(), SHUT_WR) != 0) return Answer::Gone;
    if (!wait_for_input(caller.get(), kAnswerTimeoutMs)) return Answer::None;
    char answer = 0;
    return read(caller.get(), &answer, 1) == 1 && answer == kTaken ? Answer::Taken : Answer::Gone;
}

// Only for the one that holds the lock, so a socket that is there already belongs to nobody.
int listen_at(const sockaddr_un &address) {
    File listener(socket(AF_UNIX, SOCK_STREAM, 0));
    unlink(address.sun_path);
    if (listener.get() < 0 || bind(listener.get(), reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0 || listen(listener.get(), SOMAXCONN) != 0) return (int)kNoHandle;
    fcntl(listener.get(), F_SETFL, O_NONBLOCK);
    return listener.release();
}

// A pipe end that cannot be in the way of kStartedFd.
int move_up(int fd) {
    const int moved = fcntl(fd, F_DUPFD, kStartedFd + 1);
    close(fd);
    return moved;
}

} // namespace

// ---- Giving the terminal back ----

// A fresh start instead of only a fork, which Apple's frameworks do not survive.
std::optional<int> leave_terminal(char **arguments) {
    if (getenv(kBackgroundVariable)) {
        unsetenv(kBackgroundVariable);
        fcntl(kStartedFd, F_SETFD, FD_CLOEXEC);
        setsid(); // closing the terminal no longer ends this process
        in_background = true;
        return {};
    }
    const std::string program = program_path();
    int ends[2];
    if (started_by_desktop() || program.empty() || pipe(ends) != 0) return {};
    const File input(move_up(ends[0]));
    File output(move_up(ends[1]));
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, output.get(), kStartedFd);
    pid_t child = 0;
    setenv(kBackgroundVariable, "1", 1);
    const int failed = posix_spawn(&child, program.c_str(), &actions, nullptr, arguments, environ);
    unsetenv(kBackgroundVariable);
    posix_spawn_file_actions_destroy(&actions);
    if (failed) return {}; // then it stays in the foreground
    output.close_now();
    char started = 0;
    ssize_t size;
    do size = read(input.get(), &started, 1); while (size < 0 && errno == EINTR);
    if (size == 1) return 0;
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

void report_started() {
    if (!in_background) return;
    if (const File nothing(open("/dev/null", O_RDWR)); nothing.get() >= 0) for (const int stream : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) dup2(nothing.get(), stream);
    send_all(kStartedFd, {&kStarted, 1});
    close(kStartedFd);
    in_background = false;
}

// ---- One Marko per desktop ----

Instance::~Instance() {
    if (requests_ != kNoHandle) close((int)requests_);
    if (lock_ != kNoHandle) close((int)lock_);
}

// Without an answer this Marko opens a window of its own, so one that hangs is not in the way.
bool Instance::hand_over(const OpenRequest &request) {
    constexpr int kAttempts = 40, kRetryDelayUs = 25'000;
    const std::string path = instance_path();
    const std::optional<sockaddr_un> address = socket_address(path);
    if (path.empty() || !address) return false;
    signal(SIGPIPE, SIG_IGN); // the other side may close early
    File lock(open((path + ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600));
    if (lock.get() < 0) return false;
    for (int attempt = 0; attempt < kAttempts; attempt++) {
        if (flock(lock.get(), LOCK_EX | LOCK_NB) == 0) {
            lock_ = lock.release();
            requests_ = listen_at(*address);
            return false;
        }
        if (started_by_desktop()) return false; // its files are still to come
        const Answer answer = ask(*address, request);
        if (answer != Answer::Gone) return answer == Answer::Taken;
        usleep(kRetryDelayUs);
    }
    return false;
}

std::optional<OpenRequest> Instance::next_request() {
    constexpr int kRequestTimeoutMs = 200;
    const File caller(accept((int)requests_, nullptr, nullptr));
    if (caller.get() < 0) return {};
    std::string message;
    char buffer[4096];
    while (true) {
        if (message.size() > kMaxRequestBytes || !wait_for_input(caller.get(), kRequestTimeoutMs)) return {};
        const ssize_t size = read(caller.get(), buffer, sizeof(buffer));
        if (size < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (size < 0) return {};
        if (size == 0) break;
        message.append(buffer, (size_t)size);
    }
    const size_t separator = message.find('\0');
    if (separator == message.npos || !send_all(caller.get(), {&kTaken, 1})) return {};
    return OpenRequest{.path = message.substr(separator + 1), .activation_token = message.substr(0, separator)};
}

std::string take_activation_token() {
    constexpr const char *kVariable = "XDG_ACTIVATION_TOKEN";
    const char *value = getenv(kVariable);
    std::string token = value ? value : "";
    unsetenv(kVariable);
    return token;
}
