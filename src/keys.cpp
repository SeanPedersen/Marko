// See keys.h.
#include "keys.h"

#include <utility>

std::string shortcut_label(std::string_view text) {
    std::string label(text);
#ifdef __APPLE__
    constexpr std::pair<std::string_view, std::string_view> kNames[] = {{"Alt+Left", "Cmd+["}, {"Alt+Right", "Cmd+]"}, {"Ctrl+Tab", "Control+Tab"}, {"Ctrl+", "Cmd+"}};
    for (const auto &[usual, mac] : kNames) if (const size_t at = label.find(usual); at != label.npos) return label.replace(at, usual.size(), mac);
#endif
    return label;
}
