// Lifecycle, geometry, scrolling, settings and timers.
#include "app.h"
#include "clock.h"
#include "paths.h"
#include "platform/system.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <filesystem>

namespace {

constexpr float kScrollTimeConstantMs = 35;
constexpr int64_t kNoticeMs = 2500;
constexpr float kMinColumn = 80;

float column_limit(ColumnWidth width) {
    constexpr float kCompact = 600, kWide = 900, kUnlimited = 1e6f;
    switch (width) {
        case ColumnWidth::Compact: return kCompact;
        case ColumnWidth::Wide: return kWide;
        case ColumnWidth::Full: return kUnlimited;
        default: return kTextColumnWidth;
    }
}

} // namespace

// ---- Lifecycle ----

const WindowSize &App::load_session() {
    store_.load(join_path(state_directory(), "session"));
    return store_.data().window;
}

bool App::start(const std::string &path, std::string &error) {
    if (window_) window_->set_title_bar_height(kTitleBarHeight);
    if (settings().typeface == Typeface::Serif) fonts_.load_serif();
    if (path.empty()) {
        restore_session(false);
        return true;
    }
    const std::string target = normal_path(path);
    if (std::error_code ec; std::filesystem::is_directory(target, ec)) {
        const bool continued = store_.data().folder == target;
        store_.change([target, continued](Session &s) { s.folder = target; if (!continued) s.tabs.clear(); });
        restore_session(true);
        return true;
    }
    if (!load(target, error)) return false; // reported on the terminal instead of in the window
    restore_session(false, target);
    return true;
}

void App::finish() {
    finish_all_jobs();
    remember_session();
    remember_window_size();
    store_.flush();
}

void App::resize(int width, int height, float scale) {
    width_ = width;
    height_ = height;
    scale_ = scale;
    relayout();
}

std::array<Waitable, 3> App::waitables() const { return {{{watch_.handle()}, {process_.handle()}, {print_dialog_.handle()}}}; }

void App::on_ready(std::span<const Waitable> ready) {
    constexpr int64_t kFolderRefreshDelayMs = 200; // saving causes several events
    if (ready[1].ready) finish_job();
    if (ready[2].ready) update_print();
    if (!ready[0].ready) return;
    FileWatch::Changes changes = watch_.read();
    if (changes.file && FileWatch::kSettleMs == 0) file_changed();
    else if (changes.file) arm(Timer::FileReload, FileWatch::kSettleMs);
    std::erase_if(changes.moved, [&](const auto &move) { return std::ranges::contains(git_directories_, parent_path(move.first)); }); // git writes its files that way
    moves_.insert(moves_.end(), changes.moved.begin(), changes.moved.end());
    if (changes.folders) arm(Timer::FolderRefresh, kFolderRefreshDelayMs);
}

// ---- Geometry ----

float App::sidebar_width() const {
    if (!settings().sidebar_open || (float)width_ < px(kMinWidthForSidebar)) return 0;
    return std::round(px(dragged_sidebar_width_ > 0 ? dragged_sidebar_width_ : settings().sidebar_width));
}

float App::content_top() const {
    if (!has_document()) return px(kTitleBarHeight);
    return px(kTitleBarHeight + kHeaderHeight + (toolbar_visible() ? kToolbarHeight : 0));
}

// The text is centered in the window, and the sidebar and outline lie in its margins. It moves aside or gets narrower only where they would not fit.
App::Columns App::columns() const {
    const float unit = scale_ * settings().zoom, padding = px(kPagePadding), window = (float)width_;
    const bool outlined = settings().outline_open && !headings_.empty() && content_right() - content_left() >= px(kMinWidthForOutline);
    const float outline = outlined ? px(kOutlineWidth + kOutlineGap) : 0, sidebar = sidebar_width() > 0 ? sidebar_width() + px(kSidebarGap) : 0;
    const float left = std::max(padding, settings().sidebar_right ? 0 : sidebar) + (settings().outline_right ? 0 : outline);
    const float right = window - std::max(padding, settings().sidebar_right ? sidebar : 0) - (settings().outline_right ? outline : 0);
    Columns c;
    c.text_width = std::floor(std::max(std::min(right - left, column_limit(settings().column_width) * unit), px(kMinColumn)));
    c.text_x = std::round(std::max(left, std::min((window - c.text_width) / 2, right - c.text_width)));
    if (!outlined) return c;
    c.outline_width = px(kOutlineWidth);
    c.outline_x = settings().outline_right ? c.text_x + c.text_width + px(kOutlineGap) : c.text_x - outline;
    return c;
}

float App::max_scroll() const { return showing_board() ? 0 : std::max(0.0f, layout_.height + 2 * px(kPagePadding) - viewport_height()); }

// Keeps the first visible block in place, whatever changed.
void App::relayout() {
    dirty_ = true;
    if (width_ <= 0) return;
    if (showing_board()) {
        layout_ = {};
        place_change_marks();
        return layout_board();
    }
    const size_t anchor = layout_.blocks.size() == editor_.doc.blocks.size() ? layout_.first_block_below(scroll_ - px(kPagePadding)) : kNone;
    const bool anchored = anchor < layout_.blocks.size() && scroll_ > 0;
    const float within = anchored ? scroll_ - block_y(anchor) : 0;

    const Columns column = columns();
    const float unit = scale_ * settings().zoom, size = (settings().text_size ? (float)settings().text_size : kTextSize) * unit;
    layout_ = {}; // release before building the replacement
    layout_ = layout_document(editor_.doc, fonts_, {.x = column.text_x, .width = column.text_width, .text_size = size, .line_height = std::round(size * kTextLineHeight), .typeface = settings().typeface, .unit = unit});
    place_change_marks();
    scroll_to(anchored ? block_y(anchor) + within : scroll_, false);
}

void App::scroll_to(float y, bool animate) {
    scroll_target_ = std::round(std::clamp(y, 0.0f, max_scroll()));
    if (!animate) scroll_ = scroll_target_;
    dirty_ = true;
}

size_t App::current_heading() const {
    const float line = scroll_ + viewport_height() * 0.15f;
    const auto after = std::ranges::partition_point(headings_, [&](uint32_t block) { return block_y(block) <= line; });
    return after == headings_.begin() ? 0 : (size_t)(after - headings_.begin()) - 1;
}

// ---- Settings ----

void App::change_settings(const std::function<void(Settings &)> &change) {
    store_.change([change](Session &session) { change(session.settings); });
    save_session_soon();
    relayout();
}

// Remembers the theme being left if it is of the other kind, so toggle_dark comes back to it.
void App::set_theme(size_t index) {
    const auto next = (uint32_t)(index % kThemes.size());
    const bool other_kind = kThemes[next].dark() != theme().dark();
    change_settings([next, other_kind](Settings &s) {
        if (other_kind) s.other_theme = s.theme;
        s.theme = next;
    });
}

void App::toggle_dark() {
    constexpr size_t kWhite = 0, kNight = 3;
    const bool dark = theme().dark();
    const size_t other = settings().other_theme;
    set_theme(other < kThemes.size() && kThemes[other].dark() != dark ? other : dark ? kWhite : kNight);
}

void App::zoom_by(float factor) {
    const float zoom = factor == 0 ? 1 : std::clamp(settings().zoom * factor, kMinZoom, kMaxZoom);
    change_settings([zoom](Settings &s) { s.zoom = zoom; });
}

void App::choose_setting(uint32_t row, uint32_t option) {
    if (row == 0) return set_theme(option);
    if (row == 2 && (Typeface)option == Typeface::Serif) fonts_.load_serif();
    change_settings([row, option](Settings &s) {
        const uint32_t size = s.text_size ? s.text_size : (uint32_t)kTextSize;
        switch (row) {
            case 1: s.column_width = (ColumnWidth)option; return;
            case 2: s.typeface = (Typeface)option; return;
            case 3: s.text_size = option == 2 ? 0 : std::clamp(option == 0 ? size - 1 : size + 1, kMinTextSize, kMaxTextSize); return;
            case 4: s.sidebar_right = option == 1; return;
            case 5: s.outline_right = option == 1; return;
            default: return;
        }
    });
}

// ---- Timers ----

void App::arm(Timer timer, int64_t delay_ms) { timers_[(size_t)timer] = now_ms() + delay_ms; }

bool App::held_back(Timer timer) const { return timer == Timer::Autosave && (dialog_ != Dialog::None || changing_files()); }

void App::fire(Timer timer) {
    switch (timer) {
        case Timer::Notice: dirty_ = true; return;
        case Timer::Tooltip: tooltip_shown_ = dirty_ = true; return;
        case Timer::Autosave: save(false, false); return;
        case Timer::SessionSave: remember_session(); return store_.flush();
        case Timer::FileReload: return has_document() ? file_changed() : (void)0;
        case Timer::FolderRefresh: return folder_changed();
        case Timer::GitStatus: return refresh_git();
        case Timer::Search: return continue_search();
        case Timer::Suggestions: return continue_suggestions();
        case Timer::Count: return;
    }
}

void App::save_session_soon() {
    constexpr int64_t kDelayMs = 500;
    arm(Timer::SessionSave, kDelayMs);
}

void App::notify(std::string text) {
    notice_ = std::move(text);
    arm(Timer::Notice, kNoticeMs);
    dirty_ = true;
}

void App::tick(int64_t now) {
    const float elapsed = std::clamp((float)(now - last_tick_ms_), 1.0f, 50.0f);
    last_tick_ms_ = now;
    for (size_t i = 0; i < timers_.size(); i++) {
        if (!timers_[i] || now < timers_[i] || held_back((Timer)i)) continue;
        timers_[i] = 0;
        fire((Timer)i);
    }
    open_requested();
    if (scroll_ == scroll_target_) return;
    scroll_ += (scroll_target_ - scroll_) * (1 - std::exp(-elapsed / kScrollTimeConstantMs));
    if (std::abs(scroll_target_ - scroll_) < 0.5f) scroll_ = scroll_target_;
    dirty_ = true;
}

int App::wait_ms(int64_t now) const {
    int64_t next = INT64_MAX;
    for (size_t i = 0; i < timers_.size(); i++) if (timers_[i] && !held_back((Timer)i)) next = std::min(next, timers_[i]);
    return next == INT64_MAX ? -1 : (int)std::clamp<int64_t>(next - now, 0, INT_MAX);
}
