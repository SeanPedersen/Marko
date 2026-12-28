// What launch.cpp needs to know about the system it runs on.
#pragma once
#include <string>

std::string instance_path();      // where the running Marko can be reached, in a folder that only this user can enter; empty if there is none
std::string program_path();       // of this executable, without symbolic links
bool started_by_desktop();        // rather than from a terminal, if that makes a difference: files to open then arrive as events of the window
