// Small questions and requests to the desktop.
#pragma once
#include <optional>
#include <string>

std::string home_directory();
std::string state_directory();                      // for the session; not created
bool uses_letter_paper();                           // rather than A4
void open_externally(const std::string &target);    // a web address or a file, in the user's program for it
void show_in_file_manager(const std::string &path); // selected, if the file manager can do that
void report_failure(const std::string &message);    // before there is a window
std::optional<int> start_platform(int argc, char **argv); // first thing in main; an exit code if this process was only started to help another one
