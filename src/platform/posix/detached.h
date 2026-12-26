// Starting programs that marko does not wait for.
#pragma once
#include <string>
#include <vector>

void run_detached(const std::vector<std::string> &arguments); // outlives marko, output discarded
