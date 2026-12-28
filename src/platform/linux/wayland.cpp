// Wayland wire protocol: messages are {object, size<<16|opcode, args...}; opcodes follow the protocol XML order.
#include "wayland.h"
#include "../../clock.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>

#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

constexpr uint32_t kDisplay = 1;
constexpr uint32_t kFormatXrgb8888 = 1;
constexpr const char *kTextMimeTypes[] = {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING"};

namespace req {
enum Display { kSync, kGetRegistry };
enum Compositor { kCreateSurface };
enum Shm { kCreatePool };
enum ShmPool { kCreateBuffer, kPoolDestroy };
enum Buffer { kBufferDestroy };
enum Surface { kAttach = 1, kFrame = 3, kCommit = 6, kSetBufferScale = 8, kDamageBuffer = 9 };
enum Seat { kGetPointer, kGetKeyboard };
enum WmBase { kGetXdgSurface = 2, kPong = 3 };
enum XdgSurface { kGetToplevel = 1, kSetGeometry = 3, kAckConfigure = 4 };
enum Toplevel { kSetTitle = 2, kSetAppId = 3, kMove = 5, kResize = 6, kSetMinSize = 8, kSetMaximized = 9, kUnsetMaximized = 10, kSetMinimized = 13 };
enum Viewporter { kGetViewport = 1 };
enum Viewport { kSetDestination = 2 };
enum FractionalManager { kGetFractionalScale = 1 };
enum CursorManager { kGetCursorDevice = 1 };
enum CursorDevice { kSetShape = 1 };
enum DataManager { kCreateSource, kGetDevice };
enum DataSource { kOffer, kSourceDestroy };
enum DataDevice { kSetSelection = 1 };
enum DataOffer { kReceive = 1, kOfferDestroy = 2 };
enum Activation { kGetToken = 1, kActivate = 2 };
enum ActivationToken { kSetSerial, kSetTokenAppId, kTokenCommit = 3, kTokenDestroy };
} // namespace req

} // namespace

class WaylandWindow::Message {
public:
    Message(uint32_t object, uint32_t opcode) : opcode_(opcode) { words_ = {object, 0}; }
    Message &u32(uint32_t v) { words_.push_back(v); return *this; }
    Message &i32(int32_t v) { return u32((uint32_t)v); }
    Message &str(std::string_view s) {
        u32((uint32_t)s.size() + 1);
        const size_t at = words_.size();
        words_.resize(at + (s.size() + 4) / 4, 0);
        memcpy(&words_[at], s.data(), s.size());
        return *this;
    }
    std::vector<uint32_t> finish() const {
        auto out = words_;
        out[1] = (uint32_t)(out.size() * 4) << 16 | opcode_;
        return out;
    }

private:
    uint32_t opcode_;
    std::vector<uint32_t> words_;
};

// Bounds-checked: a short message yields zeros instead of reading past the end.
class WaylandWindow::Reader {
public:
    Reader(const char *data, size_t size) : data_(data), size_(size) {}
    uint32_t u32() {
        uint32_t v = 0;
        if (pos_ + 4 <= size_) memcpy(&v, data_ + pos_, 4);
        pos_ += 4;
        return v;
    }
    int32_t i32() { return (int32_t)u32(); }
    float fixed() { return i32() / 256.0f; }
    std::string_view array() {
        const size_t n = u32(), at = pos_;
        if (at > size_ || n > size_ - at) return {};
        pos_ += (n + 3) & ~size_t{3};
        return {data_ + at, n};
    }
    std::string_view str() {
        auto s = array();
        if (!s.empty()) s.remove_suffix(1); // trailing NUL
        return s;
    }

private:
    const char *data_;
    size_t size_, pos_ = 0;
};

std::string wayland_socket_path() {
    const char *display = getenv("WAYLAND_DISPLAY"), *runtime = getenv("XDG_RUNTIME_DIR");
    const std::string name = display && *display ? display : "wayland-0";
    return name[0] == '/' ? name : std::string(runtime ? runtime : "") + "/" + name;
}

std::unique_ptr<Window> make_window() { return std::make_unique<WaylandWindow>(); }

// ---- Connection ----

WaylandWindow::~WaylandWindow() {
    for (Buffer &b : buffers_) if (b.data) munmap(b.data, (size_t)b.w * b.h * 4);
    for (const int fd : fds_) close(fd);
    if (socket_ >= 0) close(socket_);
}

uint32_t WaylandWindow::new_id() {
    if (free_ids_.empty()) return ++last_id_;
    const uint32_t id = free_ids_.back();
    free_ids_.pop_back();
    return id;
}

void WaylandWindow::send(const Message &message, int fd) {
    const auto words = message.finish();
    const char *data = reinterpret_cast<const char *>(words.data());
    size_t left = words.size() * 4;
    while (left > 0 && socket_ >= 0) {
        iovec iov{const_cast<char *>(data), left};
        msghdr header{};
        header.msg_iov = &iov;
        header.msg_iovlen = 1;
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))]{};
        if (fd >= 0) {
            header.msg_control = control;
            header.msg_controllen = sizeof(control);
            cmsghdr *c = CMSG_FIRSTHDR(&header);
            c->cmsg_level = SOL_SOCKET;
            c->cmsg_type = SCM_RIGHTS;
            c->cmsg_len = CMSG_LEN(sizeof(int));
            memcpy(CMSG_DATA(c), &fd, sizeof(int));
        }
        const ssize_t n = sendmsg(socket_, &header, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { fatal_ = "lost connection to the compositor"; return; }
        fd = -1;
        data += n;
        left -= (size_t)n;
    }
}

int WaylandWindow::take_fd() {
    if (fds_.empty()) return -1;
    const int fd = fds_.front();
    fds_.pop_front();
    return fd;
}

bool WaylandWindow::read_socket() {
    constexpr size_t kReadBytes = 4096;
    constexpr size_t kMaxFds = 16;
    const size_t have = inbox_.size();
    inbox_.resize(have + kReadBytes);
    iovec iov{inbox_.data() + have, kReadBytes};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int) * kMaxFds)];
    msghdr header{};
    header.msg_iov = &iov;
    header.msg_iovlen = 1;
    header.msg_control = control;
    header.msg_controllen = sizeof(control);
    const ssize_t n = recvmsg(socket_, &header, MSG_CMSG_CLOEXEC);
    inbox_.resize(have + (size_t)std::max<ssize_t>(n, 0));
    if (n < 0) return errno == EINTR || errno == EAGAIN;
    if (n == 0) return false;
    for (cmsghdr *c = CMSG_FIRSTHDR(&header); c; c = CMSG_NXTHDR(&header, c)) {
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
        const size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        for (size_t i = 0; i < count; i++) {
            int fd = -1;
            memcpy(&fd, CMSG_DATA(c) + i * sizeof(int), sizeof(int));
            fds_.push_back(fd);
        }
    }

    size_t at = 0;
    while (at + 8 <= inbox_.size()) {
        uint32_t head[2];
        memcpy(head, &inbox_[at], 8);
        const size_t size = head[1] >> 16;
        if (size < 8) return false;
        if (at + size > inbox_.size()) break;
        dispatch(head[0], head[1] & 0xFFFF, Reader(&inbox_[at] + 8, size - 8));
        at += size;
    }
    inbox_.erase(inbox_.begin(), inbox_.begin() + (ptrdiff_t)at);
    return fatal_.empty();
}

bool WaylandWindow::roundtrip() {
    sync_callback_ = new_id();
    send(Message(kDisplay, req::kSync).u32(sync_callback_));
    while (sync_callback_) if (!read_socket()) return false;
    return true;
}

uint32_t WaylandWindow::bind(const Global &global, const char *interface, uint32_t version) {
    if (!global.name) return 0;
    const uint32_t id = new_id();
    send(Message(registry_, 0).u32(global.name).str(interface).u32(std::min(version, global.version)).u32(id));
    return id;
}

bool WaylandWindow::open(const std::string &title, const WindowSize &size, std::string &error) {
    const std::string path = wayland_socket_path();
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path)) { error = "WAYLAND_DISPLAY path is too long"; return false; }
    memcpy(address.sun_path, path.c_str(), path.size());
    socket_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (socket_ < 0 || connect(socket_, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0) {
        error = "cannot connect to Wayland at " + path;
        return false;
    }
    signal(SIGPIPE, SIG_IGN); // clipboard readers may close early

    logical_w_ = floating_w_ = size.width;
    logical_h_ = floating_h_ = size.height;
    registry_ = new_id();
    send(Message(kDisplay, req::kGetRegistry).u32(registry_));
    if (!roundtrip()) { error = fatal_; return false; }

    compositor_ = bind(compositor_global_, "wl_compositor", 6);
    shm_ = bind(shm_global_, "wl_shm", 1);
    wm_base_ = bind(wm_global_, "xdg_wm_base", 1);
    seat_ = bind(seat_global_, "wl_seat", 5);
    if (!compositor_ || !shm_ || !wm_base_) { error = "the compositor lacks wl_shm or xdg_wm_base"; return false; }

    surface_ = new_id();
    send(Message(compositor_, req::kCreateSurface).u32(surface_));
    if (const uint32_t viewporter = bind(viewporter_global_, "wp_viewporter", 1), manager = bind(fractional_global_, "wp_fractional_scale_manager_v1", 1); viewporter && manager) {
        viewport_ = new_id();
        send(Message(viewporter, req::kGetViewport).u32(viewport_).u32(surface_));
        fractional_ = new_id();
        send(Message(manager, req::kGetFractionalScale).u32(fractional_).u32(surface_));
    }
    xdg_surface_ = new_id();
    send(Message(wm_base_, req::kGetXdgSurface).u32(xdg_surface_).u32(surface_));
    toplevel_ = new_id();
    send(Message(xdg_surface_, req::kGetToplevel).u32(toplevel_));
    send(Message(toplevel_, req::kSetAppId).str("marko"));
    send(Message(toplevel_, req::kSetMinSize).i32(kMinLogicalWidth).i32(kMinLogicalHeight));
    if (size.maximized) send(Message(toplevel_, req::kSetMaximized));
    set_title(title);
    if (seat_) {
        data_manager_ = bind(data_global_, "wl_data_device_manager", 3);
        if (data_manager_) {
            data_device_ = new_id();
            send(Message(data_manager_, req::kGetDevice).u32(data_device_).u32(seat_));
        }
    }
    activation_ = bind(activation_global_, "xdg_activation_v1", 1);
    send(Message(surface_, req::kCommit));
    while (!configured_) if (!read_socket()) { error = fatal_.empty() ? "the compositor closed the connection" : fatal_; return false; }
    return true;
}

// ---- Event handling ----

void WaylandWindow::on_global(Reader &args) {
    const uint32_t name = args.u32();
    const auto interface = args.str();
    const Global global{name, args.u32()};
    const std::pair<std::string_view, Global *> wanted[] = {
        {"wl_compositor", &compositor_global_}, {"wl_shm", &shm_global_}, {"wl_seat", &seat_global_}, {"xdg_wm_base", &wm_global_},
        {"wp_viewporter", &viewporter_global_}, {"wp_fractional_scale_manager_v1", &fractional_global_},
        {"wp_cursor_shape_manager_v1", &cursor_global_}, {"wl_data_device_manager", &data_global_}, {"xdg_activation_v1", &activation_global_}};
    for (const auto &[wanted_name, slot] : wanted) if (interface == wanted_name && !slot->name) *slot = global;
}

void WaylandWindow::dispatch(uint32_t object, uint32_t opcode, Reader args) {
    if (object == kDisplay) {
        if (opcode == 1) { free_ids_.push_back(args.u32()); return; }
        const uint32_t culprit = args.u32(), code = args.u32();
        fatal_ = "Wayland protocol error on object " + std::to_string(culprit) + " (" + std::to_string(code) + "): " + std::string(args.str());
        return;
    }
    if (object == registry_) { if (opcode == 0) on_global(args); return; }
    if (object == sync_callback_) { sync_callback_ = 0; return; }
    if (object == frame_callback_) { frame_callback_ = 0; frame_pending_ = false; return; }
    if (object == wm_base_) { send(Message(wm_base_, req::kPong).u32(args.u32())); return; }
    if (object == xdg_surface_) return apply_configure(args.u32());
    if (object == toplevel_) {
        if (opcode == 1) { events_.push_back({.kind = Event::Kind::Close}); return; }
        if (opcode != 0) return;
        pending_w_ = args.i32();
        pending_h_ = args.i32();
        pending_maximized_ = false;
        const auto states = args.array();
        for (size_t i = 0; i + 4 <= states.size(); i += 4) {
            uint32_t state = 0;
            memcpy(&state, states.data() + i, 4);
            if (state == 1 || state == 2) pending_maximized_ = true; // maximized or fullscreen
        }
        return;
    }
    if (object == surface_) { if (opcode == 2 && !fractional_) set_scale(args.i32() * 120); return; }
    if (object == fractional_ && fractional_) return set_scale(args.i32());
    if (object == seat_) {
        if (opcode != 0) return;
        const uint32_t capabilities = args.u32();
        if ((capabilities & 1) && !pointer_) {
            pointer_ = new_id();
            send(Message(seat_, req::kGetPointer).u32(pointer_));
            if (const uint32_t manager = bind(cursor_global_, "wp_cursor_shape_manager_v1", 1)) {
                cursor_device_ = new_id();
                send(Message(manager, req::kGetCursorDevice).u32(cursor_device_).u32(pointer_));
            }
        }
        if ((capabilities & 2) && !keyboard_) {
            keyboard_ = new_id();
            send(Message(seat_, req::kGetKeyboard).u32(keyboard_));
        }
        return;
    }
    if (object == pointer_ && pointer_) return on_pointer(opcode, args);
    if (object == keyboard_ && keyboard_) return on_keyboard(opcode, args);
    if (object == data_source_ && data_source_) {
        if (opcode == 1) {
            const auto item = std::ranges::find(selection_, args.str(), &ClipboardItem::mime);
            write_selection(take_fd(), item == selection_.end() ? std::string_view() : std::string_view(item->data));
        }
        if (opcode == 2) {
            send(Message(data_source_, req::kSourceDestroy));
            data_source_ = 0;
            selection_ = {};
        }
        return;
    }
    if (object == activation_token_ && activation_token_) {
        send(Message(activation_, req::kActivate).str(args.str()).u32(surface_));
        send(Message(activation_token_, req::kTokenDestroy));
        activation_token_ = 0;
        return;
    }
    if (object == data_device_ && data_device_) return on_data_device(opcode, args);
    if (object == incoming_offer_.id && object) {
        if (opcode == 0) incoming_offer_.types.emplace_back(args.str());
        return;
    }
    for (Buffer &b : buffers_) if (b.id == object && b.id) b.busy = false;
}

void WaylandWindow::apply_configure(uint32_t serial) {
    send(Message(xdg_surface_, req::kAckConfigure).u32(serial));
    const int w = pending_w_ > 0 ? pending_w_ : floating_w_, h = pending_h_ > 0 ? pending_h_ : floating_h_; // 0: the window decides
    const bool changed = !configured_ || w != logical_w_ || h != logical_h_ || pending_maximized_ != maximized_;
    logical_w_ = w;
    logical_h_ = h;
    maximized_ = pending_maximized_;
    if (!maximized_) {
        floating_w_ = w;
        floating_h_ = h;
    }
    configured_ = true;
    geometry_dirty_ = true;
    if (changed) push_resize();
}

void WaylandWindow::set_scale(int scale120) {
    if (scale120 <= 0 || scale120 == scale120_) return;
    scale120_ = scale120;
    geometry_dirty_ = true;
    push_resize();
}

void WaylandWindow::push_resize() {
    if (events_.empty() || events_.back().kind != Event::Kind::Resize) events_.push_back({.kind = Event::Kind::Resize});
}

Event WaylandWindow::pointer_event(Event::Kind kind) const {
    return {.kind = kind, .x = pointer_x_ * scale(), .y = pointer_y_ * scale(), .mods = mods_};
}

void WaylandWindow::on_pointer(uint32_t opcode, Reader &args) {
    enum { kEnter, kLeave, kMotion, kButton, kAxis, kFrame, kAxisSource };
    switch (opcode) {
        case kEnter:
            pointer_serial_ = args.u32();
            args.u32();
            pointer_x_ = args.fixed();
            pointer_y_ = args.fixed();
            cursor_ = Cursor{}; // the shape is undefined after entering
            set_cursor(Cursor::Default);
            events_.push_back(pointer_event(Event::Kind::PointerMove));
            return;
        case kLeave: events_.push_back({.kind = Event::Kind::PointerLeave}); return;
        case kMotion: {
            args.u32();
            pointer_x_ = args.fixed();
            pointer_y_ = args.fixed();
            const Event moved = pointer_event(Event::Kind::PointerMove);
            if (!events_.empty() && events_.back().kind == Event::Kind::PointerMove) events_.back() = moved;
            else events_.push_back(moved);
            return;
        }
        case kButton: {
            input_serial_ = args.u32();
            const uint32_t time = args.u32(), button = args.u32();
            Event e = pointer_event(args.u32() ? Event::Kind::PointerDown : Event::Kind::PointerUp);
            e.time_ms = time;
            e.button = button;
            events_.push_back(e);
            return;
        }
        case kAxis: {
            args.u32();
            Event e = pointer_event(Event::Kind::Scroll);
            e.horizontal = args.u32() == 1;
            e.delta = args.fixed();
            e.smooth_device = !wheel_source_;
            events_.push_back(e);
            return;
        }
        case kAxisSource: wheel_source_ = args.u32() == 0; return;
        default: return;
    }
}

void WaylandWindow::on_keyboard(uint32_t opcode, Reader &args) {
    enum { kKeymap, kEnter, kLeave, kKey, kModifiers, kRepeatInfo };
    switch (opcode) {
        case kKeymap: {
            args.u32();
            load_keymap(take_fd(), args.u32());
            return;
        }
        case kEnter: focus_serial_ = args.u32(); events_.push_back({.kind = Event::Kind::FocusGained}); return;
        case kLeave: repeat_code_ = 0; dead_key_ = 0; events_.push_back({.kind = Event::Kind::FocusLost}); return;
        case kKey: {
            input_serial_ = args.u32();
            const uint32_t time = args.u32(), code = args.u32();
            if (args.u32() == 0) { if (code == repeat_code_) repeat_code_ = 0; return; }
            press_key(code, time);
            repeat_code_ = repeat_rate_ > 0 ? code : 0;
            repeat_due_ms_ = now_ms() + repeat_delay_ms_;
            return;
        }
        case kModifiers: {
            args.u32();
            const uint32_t depressed = args.u32(), latched = args.u32(), locked = args.u32();
            mods_ = modifiers_from_mask(depressed | latched | locked);
            key_group_ = args.u32();
            return;
        }
        case kRepeatInfo: repeat_rate_ = args.i32(); repeat_delay_ms_ = args.i32(); return;
        default: return;
    }
}

void WaylandWindow::load_keymap(int fd, uint32_t size) {
    if (fd < 0) return;
    void *text = size ? mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    if (text == MAP_FAILED) return;
    keymap_.parse({static_cast<const char *>(text), size - 1});
    munmap(text, size);
}

void WaylandWindow::press_key(uint32_t code, uint32_t time_ms) {
    char32_t key = keymap_.lookup(code, mods_, key_group_);
    if (is_dead_key(key)) { dead_key_ = key; return; }
    if (key && dead_key_) {
        if (const char32_t composed = compose(dead_key_, key)) key = composed;
        dead_key_ = 0;
    }
    if (key) events_.push_back({.kind = Event::Kind::Key, .time_ms = time_ms, .key = key, .mods = mods_});
}

void WaylandWindow::repeat_key_if_due() {
    if (!repeat_code_ || now_ms() < repeat_due_ms_) return;
    press_key(repeat_code_, 0);
    repeat_due_ms_ = now_ms() + 1000 / repeat_rate_;
}

int WaylandWindow::next_timeout(int timeout_ms) const {
    if (!repeat_code_) return timeout_ms;
    const int until_repeat = (int)std::max<int64_t>(0, repeat_due_ms_ - now_ms());
    return timeout_ms < 0 ? until_repeat : std::min(timeout_ms, until_repeat);
}

bool WaylandWindow::wait(int timeout_ms, std::span<Waitable> others) {
    std::vector<pollfd> fds{{socket_, POLLIN, 0}};
    for (const Waitable &other : others) fds.push_back({(int)other.handle, POLLIN, 0}); // poll ignores negative ones
    const int ready = poll(fds.data(), fds.size(), events_.empty() ? next_timeout(timeout_ms) : 0);
    for (size_t i = 0; i < others.size(); i++) others[i].ready = fds[i + 1].revents != 0;
    if (ready > 0 && (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) && !read_socket()) {
        if (!fatal_.empty()) fprintf(stderr, "marko: %s\n", fatal_.c_str());
        return false;
    }
    repeat_key_if_due();
    return fatal_.empty();
}

bool WaylandWindow::next_event(Event &out) {
    if (events_.empty()) return false;
    out = events_.front();
    events_.pop_front();
    return true;
}

// ---- Drawing ----

bool WaylandWindow::create_buffer(Buffer &buffer, int w, int h) {
    const size_t bytes = (size_t)w * h * 4;
    const int fd = memfd_create("marko-frame", MFD_CLOEXEC);
    if (fd < 0) return false;
    void *data = ftruncate(fd, (off_t)bytes) == 0 ? mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    if (data == MAP_FAILED) { close(fd); return false; }
    const uint32_t pool = new_id();
    send(Message(shm_, req::kCreatePool).u32(pool).i32((int32_t)bytes), fd);
    close(fd);
    buffer = {.id = new_id(), .data = static_cast<uint32_t *>(data), .w = w, .h = h};
    send(Message(pool, req::kCreateBuffer).u32(buffer.id).i32(0).i32(w).i32(h).i32(w * 4).u32(kFormatXrgb8888));
    send(Message(pool, req::kPoolDestroy));
    return true;
}

void WaylandWindow::destroy_buffer(Buffer &buffer) {
    if (!buffer.id) return;
    send(Message(buffer.id, req::kBufferDestroy));
    munmap(buffer.data, (size_t)buffer.w * buffer.h * 4);
    buffer = {};
}

// The second buffer is only created if the compositor still reads the first one.
bool WaylandWindow::begin_frame(Canvas &canvas) {
    const int w = width(), h = height();
    for (Buffer &b : buffers_) if (b.id && !b.busy && (b.w != w || b.h != h)) destroy_buffer(b);
    drawing_ = nullptr;
    for (Buffer &b : buffers_) if (!drawing_ && b.id && !b.busy) drawing_ = &b;
    for (Buffer &b : buffers_) if (!drawing_ && !b.id && create_buffer(b, w, h)) drawing_ = &b;
    if (!drawing_) return false;
    canvas = {.pixels = drawing_->data, .width = w, .height = h};
    canvas.reset_clip();
    return true;
}

void WaylandWindow::end_frame() {
    if (geometry_dirty_) {
        geometry_dirty_ = false;
        send(Message(xdg_surface_, req::kSetGeometry).i32(0).i32(0).i32(logical_w_).i32(logical_h_));
        if (viewport_) send(Message(viewport_, req::kSetDestination).i32(logical_w_).i32(logical_h_));
        else send(Message(surface_, req::kSetBufferScale).i32(std::max(1, scale120_ / 120)));
    }
    frame_callback_ = new_id();
    frame_pending_ = true;
    drawing_->busy = true;
    send(Message(surface_, req::kFrame).u32(frame_callback_));
    send(Message(surface_, req::kAttach).u32(drawing_->id).i32(0).i32(0));
    send(Message(surface_, req::kDamageBuffer).i32(0).i32(0).i32(drawing_->w).i32(drawing_->h));
    send(Message(surface_, req::kCommit));
}

// ---- Window management ----

void WaylandWindow::set_title(const std::string &title) { send(Message(toplevel_, req::kSetTitle).str(title.substr(0, 1000))); }

void WaylandWindow::set_cursor(Cursor cursor) {
    if (cursor == cursor_ || !cursor_device_) return;
    cursor_ = cursor;
    send(Message(cursor_device_, req::kSetShape).u32(pointer_serial_).u32((uint32_t)cursor));
}

void WaylandWindow::start_move() { send(Message(toplevel_, req::kMove).u32(seat_).u32(input_serial_)); }
void WaylandWindow::start_resize(uint32_t edges) { send(Message(toplevel_, req::kResize).u32(seat_).u32(input_serial_).u32(edges)); }
void WaylandWindow::toggle_maximized() { send(Message(toplevel_, maximized_ ? (uint32_t)req::kUnsetMaximized : (uint32_t)req::kSetMaximized)); }
void WaylandWindow::minimize() { send(Message(toplevel_, req::kSetMinimized)); }

// Terminals pass no token on. The window then asks for one itself, and the compositor decides whether that is enough for the focus.
// The request leaves out the surface: wlroots refuses one that names a surface without the focus.
void WaylandWindow::activate(const std::string &token) {
    if (!activation_ || activation_token_) return;
    if (!token.empty()) return send(Message(activation_, req::kActivate).str(token).u32(surface_));
    activation_token_ = new_id();
    send(Message(activation_, req::kGetToken).u32(activation_token_));
    if (const uint32_t serial = std::max(input_serial_, focus_serial_)) send(Message(activation_token_, req::kSetSerial).u32(serial).u32(seat_)); // some compositors insist on one, also if nothing was typed yet
    send(Message(activation_token_, req::kSetTokenAppId).str("marko"));
    send(Message(activation_token_, req::kTokenCommit));
}

void WaylandWindow::copy_text(std::string text) {
    if (text.empty()) return;
    std::vector<ClipboardItem> items;
    for (const char *mime : kTextMimeTypes) items.push_back({mime, text});
    copy(std::move(items));
}

void WaylandWindow::copy_files(const CopiedFiles &files) { copy(format_copied_files(files)); }

CopiedFiles WaylandWindow::clipboard_files() {
    CopiedFiles files = parse_gnome_files(clipboard(kGnomeFilesMime));
    return files.paths.empty() ? parse_uri_list(clipboard(kUriListMime), clipboard(kKdeCutMime)) : files;
}

void WaylandWindow::copy(std::vector<ClipboardItem> items) {
    if (!data_device_) return;
    if (data_source_) send(Message(data_source_, req::kSourceDestroy));
    selection_ = std::move(items);
    data_source_ = new_id();
    send(Message(data_manager_, req::kCreateSource).u32(data_source_));
    for (const ClipboardItem &item : selection_) send(Message(data_source_, req::kOffer).str(item.mime));
    send(Message(data_device_, req::kSetSelection).u32(data_source_).u32(input_serial_));
}

void WaylandWindow::on_data_device(uint32_t opcode, Reader &args) {
    enum { kDataOffer, kEnter, kLeave, kMotion, kDrop, kSelection };
    if (opcode == kDataOffer) { incoming_offer_ = {.id = args.u32(), .types = {}}; return; }
    if (opcode == kEnter && incoming_offer_.id) { // drag and drop is not supported
        send(Message(incoming_offer_.id, req::kOfferDestroy));
        incoming_offer_ = {};
    }
    if (opcode != kSelection) return;
    if (clipboard_offer_.id) send(Message(clipboard_offer_.id, req::kOfferDestroy));
    clipboard_offer_ = args.u32() ? std::move(incoming_offer_) : Offer{};
    incoming_offer_ = {};
}

std::vector<std::string> WaylandWindow::clipboard_types() const {
    if (!data_source_) return clipboard_offer_.types;
    std::vector<std::string> types;
    for (const ClipboardItem &item : selection_) types.push_back(item.mime);
    return types;
}

bool WaylandWindow::has_clipboard_text() const {
    const auto offered = clipboard_types();
    return std::ranges::any_of(kTextMimeTypes, [&](const char *mime) { return std::ranges::contains(offered, mime); });
}

std::string WaylandWindow::clipboard_text() {
    const auto offered = clipboard_types();
    for (const char *mime : kTextMimeTypes) if (std::ranges::contains(offered, mime)) return clipboard(mime);
    return {};
}

std::string WaylandWindow::clipboard(std::string_view mime) {
    constexpr int kStallTimeoutMs = 1000;
    constexpr size_t kMaxBytes = 64u << 20;
    if (data_source_) { // our own; asking the compositor would deadlock
        const auto item = std::ranges::find(selection_, mime, &ClipboardItem::mime);
        return item == selection_.end() ? std::string() : item->data;
    }
    int ends[2];
    if (!clipboard_offer_.id || !std::ranges::contains(clipboard_offer_.types, mime) || pipe2(ends, O_CLOEXEC) != 0) return {};
    send(Message(clipboard_offer_.id, req::kReceive).str(mime), ends[1]);
    close(ends[1]);
    std::string out;
    char buffer[16384];
    pollfd p{ends[0], POLLIN, 0};
    while (out.size() < kMaxBytes && poll(&p, 1, kStallTimeoutMs) > 0) {
        const ssize_t n = read(ends[0], buffer, sizeof(buffer));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        out.append(buffer, (size_t)n);
    }
    close(ends[0]);
    return out;
}

// Gives up on readers that stall, so a broken client cannot freeze the window.
void WaylandWindow::write_selection(int fd, std::string_view content) {
    constexpr int kStallTimeoutMs = 1000;
    if (fd < 0) return;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    for (size_t at = 0; at < content.size();) {
        const ssize_t n = write(fd, content.data() + at, content.size() - at);
        if (n > 0) { at += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        pollfd p{fd, POLLOUT, 0};
        if (n == 0 || errno != EAGAIN || poll(&p, 1, kStallTimeoutMs) <= 0) break;
    }
    close(fd);
}
