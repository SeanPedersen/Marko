// The desktop's own print dialog, for a finished PDF.
#pragma once
#include "wait.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

class PrintDialog {
public:
    enum class Result : uint8_t { Waiting, Closed, Failed }; // Closed: printed or cancelled

    PrintDialog();
    PrintDialog(const PrintDialog &) = delete;
    PrintDialog &operator=(const PrintDialog &) = delete;
    ~PrintDialog();

    bool open(std::string_view pdf, std::string_view title); // false if there is no print dialog; replaces an open one
    intptr_t handle() const;        // ready when `update` has something to do; kNoHandle when idle, or when `open` returned after the dialog was closed
    Result update();
    std::string take_pdf();         // for another way to print it
    void close();                   // takes the dialog away, if it is still open

private:
    struct Native;
    std::unique_ptr<Native> native_;
};
