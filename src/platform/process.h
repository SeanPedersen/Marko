// Runs one external program at a time without blocking the window.
#pragma once
#include "wait.h"

#include <memory>
#include <string>
#include <vector>

class Process {
public:
    Process();
    Process(const Process &) = delete;
    Process &operator=(const Process &) = delete;
    ~Process();

    // Output and errors are captured together; input is empty. False if it could not be started or another one is running.
    bool start(const std::string &directory, const std::vector<std::string> &arguments);
    bool running() const;
    intptr_t handle() const;       // ready when there is output or the program ended; kNoHandle when idle
    bool finished();               // reads what is there; true once, when the program has ended
    int exit_code() const { return exit_code_; }
    const std::string &output() const { return output_; }

private:
    struct Native;
    std::unique_ptr<Native> native_;
    int exit_code_ = 0;
    std::string output_;
};
