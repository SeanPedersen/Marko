// File operations that the C++ library does not offer in a safe form. None but replace_file overwrites anything.
#pragma once
#include "../file_ops.h"

#include <string>
#include <string_view>
#include <system_error>
#include <vector>

bool present(const std::string &path); // also true for dangling symbolic links
std::error_code create_empty_file(const std::string &path);
std::error_code rename_without_replacing(const std::string &from, const std::string &to);
std::error_code replace_file(const std::string &path, std::string_view bytes); // all or nothing; keeps the permissions
std::error_code move_to_trash(const std::string &path);
