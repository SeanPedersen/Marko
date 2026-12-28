// The freedesktop.org base directories.
#pragma once
#include <string>
#include <string_view>

std::string xdg_directory(const char *variable, std::string_view fallback_below_home);
