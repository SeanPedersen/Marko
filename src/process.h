// Runs one external program at a time without blocking the window.
#pragma once
#include <string>
#include <vector>

#include <sys/types.h>

class Process {
public:
    Process() = default;
    Process(const Process &) = delete;
    Process &operator=(const Process &) = delete;
    ~Process();

    // Output and errors are captured together; input is empty. False if it could not be started or another one is running.
    bool start(const std::string &directory, const std::vector<std::string> &arguments);
    bool running() const { return pid_ > 0; }
    int fd() const { return fd_; } // readable when there is output or the program ended; -1 when idle
    bool finished();               // reads what is there; true once, when the program has ended
    int exit_code() const { return exit_code_; }
    const std::string &output() const { return output_; }

private:
    pid_t pid_ = 0;
    int fd_ = -1, exit_code_ = 0;
    std::string output_;
};

void run_detached(const std::vector<std::string> &arguments); // outlives marko, output discarded
