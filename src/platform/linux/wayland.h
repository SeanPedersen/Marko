// A single Wayland toplevel window, spoken directly over the socket (no libwayland).
#pragma once
#include "file_clipboard.h"
#include "keymap.h"
#include "../window.h"

#include <array>
#include <deque>
#include <string>
#include <span>
#include <string_view>
#include <vector>

std::string wayland_socket_path(); // of the desktop session that the environment names

class WaylandWindow final : public Window {
public:
    ~WaylandWindow() override;

    bool open(const std::string &title, const WindowSize &size, std::string &error) override;
    bool wait(int timeout_ms, std::span<Waitable> others) override;
    bool next_event(Event &out) override;

    bool can_draw() const override { return configured_ && !frame_pending_; }
    bool begin_frame(Canvas &canvas) override; // false when the compositor still holds every buffer
    void end_frame() override;

    int width() const override { return pixels(logical_w_); }
    int height() const override { return pixels(logical_h_); }
    float scale() const override { return scale120_ / 120.0f; }
    bool maximized() const override { return maximized_; }
    WindowSize size_to_restore() const override { return {.width = floating_w_, .height = floating_h_, .maximized = maximized_}; }

    void set_title(const std::string &title) override;
    void set_cursor(Cursor cursor) override;
    void start_move() override;
    void start_resize(uint32_t edges) override;
    void toggle_maximized() override;
    void minimize() override;
    void activate(const std::string &token) override;

    void copy_text(std::string text) override;
    void copy_files(const CopiedFiles &files) override;
    std::string clipboard_text() override;
    bool has_clipboard_text() const override;
    CopiedFiles clipboard_files() override;

private:
    struct Buffer { uint32_t id = 0; uint32_t *data = nullptr; int w = 0, h = 0; bool busy = false; };
    struct Global { uint32_t name = 0, version = 0; };
    class Message;
    class Reader;

    int pixels(int logical) const { return (logical * scale120_ + 60) / 120; }
    uint32_t new_id();
    void send(const Message &message, int fd = -1);
    uint32_t bind(const Global &global, const char *interface, uint32_t version);
    bool read_socket();
    bool roundtrip();
    void dispatch(uint32_t object, uint32_t opcode, Reader args);
    void on_global(Reader &args);
    void on_pointer(uint32_t opcode, Reader &args);
    void on_keyboard(uint32_t opcode, Reader &args);
    void load_keymap(int fd, uint32_t size);
    void press_key(uint32_t code, uint32_t time_ms);
    void repeat_key_if_due();
    int next_timeout(int timeout_ms) const;
    void apply_configure(uint32_t serial);
    void set_scale(int scale120);
    void push_resize();
    void write_selection(int fd, std::string_view content);
    void copy(std::vector<ClipboardItem> items); // the same content in several formats
    std::string clipboard(std::string_view mime); // empty if it is not offered
    std::vector<std::string> clipboard_types() const;
    void on_data_device(uint32_t opcode, Reader &args);
    bool create_buffer(Buffer &buffer, int w, int h);
    void destroy_buffer(Buffer &buffer);
    int take_fd();
    Event pointer_event(Event::Kind kind) const;

    int socket_ = -1;
    std::vector<char> inbox_;
    std::deque<int> fds_;
    std::vector<uint32_t> free_ids_;
    uint32_t last_id_ = 1;
    std::string fatal_;

    Global compositor_global_, shm_global_, seat_global_, wm_global_, viewporter_global_, fractional_global_, cursor_global_, data_global_, activation_global_;
    uint32_t registry_ = 0, compositor_ = 0, shm_ = 0, seat_ = 0, wm_base_ = 0, surface_ = 0, xdg_surface_ = 0, toplevel_ = 0;
    uint32_t viewport_ = 0, fractional_ = 0, pointer_ = 0, keyboard_ = 0, cursor_device_ = 0, data_manager_ = 0, data_device_ = 0, data_source_ = 0;
    uint32_t sync_callback_ = 0, frame_callback_ = 0;
    uint32_t activation_ = 0, activation_token_ = 0; // the token only while the compositor makes one

    int logical_w_ = 0, logical_h_ = 0, pending_w_ = 0, pending_h_ = 0;
    int floating_w_ = 0, floating_h_ = 0; // the size while not maximized
    int scale120_ = 120;
    bool configured_ = false, frame_pending_ = false, maximized_ = false, pending_maximized_ = false, geometry_dirty_ = true;
    std::array<Buffer, 2> buffers_{};
    Buffer *drawing_ = nullptr;

    std::deque<Event> events_;
    float pointer_x_ = 0, pointer_y_ = 0;
    uint32_t pointer_serial_ = 0, input_serial_ = 0, focus_serial_ = 0;
    bool wheel_source_ = true;
    Cursor cursor_ = Cursor::Default;
    Keymap keymap_;
    Modifiers mods_;
    uint32_t key_group_ = 0, repeat_code_ = 0;
    int repeat_rate_ = 25, repeat_delay_ms_ = 400;
    int64_t repeat_due_ms_ = 0;
    char32_t dead_key_ = 0;
    std::vector<ClipboardItem> selection_;           // what this window offers to others
    struct Offer { uint32_t id = 0; std::vector<std::string> types; } incoming_offer_, clipboard_offer_; // what others offer
};
