// The desktop's own print dialog, through org.freedesktop.portal.Print. Speaks just enough of the D-Bus protocol for that one call.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>

class PrintDialog {
public:
    enum class Result : uint8_t { Waiting, Closed, Failed }; // Closed: printed or cancelled

    PrintDialog() = default;
    PrintDialog(const PrintDialog &) = delete;
    PrintDialog &operator=(const PrintDialog &) = delete;
    ~PrintDialog() { close(); }

    bool open(std::string_view pdf, std::string_view title); // false if there is no session bus; replaces an open dialog
    int fd() const { return bus_; } // readable when `update` has something to do; -1 when idle
    Result update();
    std::string take_pdf();         // for another way to print it
    void close();                   // takes the dialog away, if it is still open

private:
    Result handle(std::string_view message);

    int bus_ = -1, pdf_ = -1;
    std::string received_;
};
