// The window, its input and the clipboard. Each operating system has its own implementation behind this interface.
#pragma once
#include "../canvas.h"
#include "../keys.h"
#include "wait.h"
#include "window_size.h"

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

enum class Cursor : uint32_t { // numbered as in the Wayland cursor-shape protocol
    Default = 1, Pointer = 4, Text = 9, ResizeE = 18, ResizeN = 19, ResizeNE = 20, ResizeNW = 21, ResizeS = 22, ResizeSE = 23, ResizeSW = 24, ResizeW = 25, ResizeColumn = 30,
};

enum ResizeEdge : uint32_t { kEdgeNone = 0, kEdgeTop = 1, kEdgeBottom = 2, kEdgeLeft = 4, kEdgeRight = 8 };

enum MouseButton : uint32_t { kLeftButton = 0x110, kRightButton, kMiddleButton, kSideButton, kExtraButton }; // evdev codes

inline constexpr float kWheelStep = 15; // Scroll events report this much per wheel notch
inline constexpr float kTouchpadSpeed = 1.8f; // pixels scrolled per unit that a smooth device reports

struct Event {
    enum class Kind : uint8_t { Resize, Close, Key, PointerMove, PointerLeave, PointerDown, PointerUp, Scroll, FocusGained, FocusLost, OpenFile } kind;
    float x = 0, y = 0;       // pointer position in physical pixels
    float delta = 0;          // Scroll: logical pixels, positive = down
    bool smooth_device = false; // Scroll: touchpad rather than wheel
    bool horizontal = false;    // Scroll: sideways, positive = right
    uint32_t button = 0;      // MouseButton
    uint32_t time_ms = 0;
    char32_t key = 0;
    Modifiers mods;
    std::string path = {};    // OpenFile: from the file manager or the command line while Marko is running
};

struct CopiedFiles { std::vector<std::string> paths; bool cut = false; };

// Some systems keep control while the window is moved or resized, and ask to finish at once when the user logs out.
struct WindowCallbacks {
    std::function<void()> run_once; // one round of the event loop, without waiting
    std::function<bool()> quit;     // saves and finishes; false if the user has to decide something first
};

class Window {
public:
    Window() = default;
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;
    virtual ~Window() = default;

    virtual bool open(const std::string &title, const WindowSize &size, std::string &error) = 0;
    void set_callbacks(WindowCallbacks callbacks) { callbacks_ = std::move(callbacks); }
    // Waits for input or one of `others` and queues events. False when the connection to the desktop is lost.
    virtual bool wait(int timeout_ms, std::span<Waitable> others) = 0;
    virtual bool next_event(Event &out) = 0;

    virtual bool can_draw() const = 0;               // false until the last frame was shown
    virtual bool begin_frame(Canvas &canvas) = 0;    // false when no buffer is free
    virtual void end_frame() = 0;

    virtual int width() const = 0; // physical pixels
    virtual int height() const = 0;
    virtual float scale() const = 0;
    virtual bool maximized() const = 0;
    virtual WindowSize size_to_restore() const = 0; // what `open` needs to bring the window back as it is
    virtual float system_buttons_width() const { return 0; } // logical pixels at the left of the title bar; 0: Marko draws the buttons and resizes at the edges itself
    virtual void set_title_bar_height(float) {} // logical pixels; the system's buttons are centered in it

    virtual void set_title(const std::string &title) = 0;
    virtual void set_cursor(Cursor cursor) = 0;
    virtual void start_move() = 0;
    virtual void start_resize(uint32_t edges) = 0;
    virtual void toggle_maximized() = 0;
    virtual void minimize() = 0;
    virtual void activate(const std::string &) {} // brings the window to the front, for a request from another program; see launch.h for the token

    virtual void copy_text(std::string text) = 0;
    virtual void copy_files(const CopiedFiles &files) = 0;
    virtual std::string clipboard_text() = 0;
    virtual bool has_clipboard_text() const = 0;
    virtual CopiedFiles clipboard_files() = 0;

protected:
    WindowCallbacks callbacks_;
};

std::unique_ptr<Window> make_window();
