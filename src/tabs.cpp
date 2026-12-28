// See tabs.h.
#include "tabs.h"
#include "paths.h"

#include <algorithm>
#include <utility>

namespace {

constexpr size_t kMaxHistory = 50, kMaxClosed = 20;

void remember(std::vector<std::string> &list, std::string path, size_t limit) {
    list.push_back(std::move(path));
    if (list.size() > limit) list.erase(list.begin());
}

} // namespace

size_t TabList::find(std::string_view path) const {
    const auto tab = std::ranges::find(tabs, path, &Tab::path);
    return tab == tabs.end() ? kHome : (size_t)(tab - tabs.begin());
}

void TabList::open(const std::string &path, bool new_tab) {
    if (const size_t existing = find(path); existing != kHome) { active = existing; return; }
    if (new_tab || !current()) {
        const size_t at = active < tabs.size() ? active + 1 : tabs.size();
        tabs.insert(tabs.begin() + (ptrdiff_t)at, Tab{.path = path});
        active = at;
        return;
    }
    Tab &tab = tabs[active];
    remember(tab.back, std::move(tab.path), kMaxHistory);
    tab = {.path = path, .back = std::move(tab.back)};
}

bool TabList::step_history(bool forward) {
    Tab *tab = current();
    if (!tab || (forward ? tab->forward : tab->back).empty()) return false;
    std::vector<std::string> back = std::move(tab->back), ahead = std::move(tab->forward);
    std::vector<std::string> &from = forward ? ahead : back, &to = forward ? back : ahead;
    std::string path = std::move(from.back());
    from.pop_back();
    remember(to, std::move(tab->path), kMaxHistory);
    *tab = {.path = std::move(path), .back = std::move(back), .forward = std::move(ahead)};
    return true;
}

void TabList::close(size_t index) {
    if (index >= tabs.size()) return;
    remember(closed_, tabs[index].path, kMaxClosed);
    tabs.erase(tabs.begin() + (ptrdiff_t)index);
    if (active == kHome) return;
    if (active > index) active--;
    if (active >= tabs.size()) active = tabs.empty() ? kHome : tabs.size() - 1;
}

void TabList::move(size_t from, size_t to) {
    if (from >= tabs.size() || to >= tabs.size() || from == to) return;
    const auto at = [&](size_t i) { return tabs.begin() + (ptrdiff_t)i; };
    if (from < to) std::rotate(at(from), at(from + 1), at(to + 1));
    else std::rotate(at(to), at(from), at(from + 1));
    if (active == from) active = to;
    else if (active != kHome && from < active && active <= to) active--;
    else if (active != kHome && to <= active && active < from) active++;
}

void TabList::cycle(bool forward) {
    if (tabs.empty()) return;
    if (active == kHome) active = forward ? 0 : tabs.size() - 1;
    else active = (active + (forward ? 1 : tabs.size() - 1)) % tabs.size();
}

void TabList::moved(std::string_view from, std::string_view to) {
    const auto update = [&](std::string &path) { if (auto next = moved_path(path, from, to)) path = std::move(*next); };
    for (Tab &tab : tabs) {
        update(tab.path);
        std::ranges::for_each(tab.back, update);
        std::ranges::for_each(tab.forward, update);
    }
    std::ranges::for_each(closed_, update);
}

std::string TabList::take_closed() {
    if (closed_.empty()) return {};
    std::string path = std::move(closed_.back());
    closed_.pop_back();
    return path;
}
