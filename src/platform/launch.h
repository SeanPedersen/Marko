// Between the command line and the window: giving the terminal back, and one Marko per desktop, which later calls hand their file to.
#pragma once
#include "wait.h"

#include <optional>
#include <string>

struct OpenRequest {
    std::string path;             // absolute; empty: only show the window
    std::string activation_token; // on Wayland, from the program that started Marko: allows the window to take the focus; may be empty
};

// Continues in a new process. The one that the terminal waits for gets an exit code, once the other one has started or failed.
std::optional<int> leave_terminal(char **arguments); // those of main
void report_started(); // from here on nothing is written to the terminal

class Instance {
public:
    Instance() = default;
    Instance(const Instance &) = delete;
    Instance &operator=(const Instance &) = delete;
    ~Instance();

    bool hand_over(const OpenRequest &request); // true if a running Marko took it; otherwise this one receives the requests of later calls
    intptr_t handle() const { return requests_; } // ready when there is a request; kNoHandle where they arrive as events of the window
    std::optional<OpenRequest> next_request();

private:
    intptr_t lock_ = kNoHandle; // held by the one that is running; the system releases it even after a crash
    intptr_t requests_ = kNoHandle;
};

std::string take_activation_token(); // removed from the environment, so that programs started later do not use it again
