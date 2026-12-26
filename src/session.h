// What marko remembers between runs: settings, recent files, and the folder and tabs of the last window.
#pragma once
#include "font.h"
#include "platform/window_size.h"

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

enum class ColumnWidth : uint8_t { Default, Compact, Wide, Full, Count };

struct Settings {
    uint32_t theme = 0;
    uint32_t other_theme = 3; // the dark one while `theme` is light, and the other way round
    float zoom = 1;
    bool sidebar_open = true, sidebar_right = false;
    float sidebar_width = 220; // logical pixels
    bool outline_open = true, outline_right = true;
    bool toolbar_open = false;
    ColumnWidth column_width = ColumnWidth::Default;
    Typeface typeface = Typeface::Sans;
    uint32_t text_size = 0; // 0: the default
};

struct SavedTab { std::string path; uint64_t caret = 0; float scroll = 0; };

struct Session {
    Settings settings;
    WindowSize window;
    std::string folder;
    std::vector<SavedTab> tabs;
    uint32_t active_tab = 0;
    std::vector<std::string> recent_files, recent_folders; // newest first
    std::set<std::string, std::less<>> expanded, pinned, sorted_by_time;
};

constexpr float kMinSidebarWidth = 160, kMaxSidebarWidth = 480;
constexpr float kMinZoom = 0.5f, kMaxZoom = 3.0f;
constexpr uint32_t kMinTextSize = 13, kMaxTextSize = 22;

std::string format_session(const Session &session);
Session parse_session(std::string_view text); // skips what it does not understand

void touch_recent(std::vector<std::string> &recent, const std::string &path, size_t limit);

// Several windows may be open, so every change is replayed on the newest file instead of overwriting it.
class SessionStore {
public:
    using Change = std::function<void(Session &)>;

    void load(std::string path);     // without a path nothing is ever written
    void change(const Change &change);
    void flush();
    bool unsaved() const { return !pending_.empty(); }
    const Session &data() const { return data_; }

private:
    std::string path_;
    Session data_;
    std::vector<Change> pending_;
};
