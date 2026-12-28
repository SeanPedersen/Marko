// Starting programs that Marko does not wait for.
#pragma once
#include <string>
#include <vector>

void run_detached(const std::vector<std::string> &arguments); // outlives Marko, output discarded
