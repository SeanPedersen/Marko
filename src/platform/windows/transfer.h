// Copying and moving files in a second process, so that the window stays usable.
#pragma once
#include <span>

inline constexpr const char *kTransferOption = "--transfer";
int run_transfers(std::span<char *const> arguments); // "move" or "copy", source and target for each; returns the exit code
