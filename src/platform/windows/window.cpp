// The window on Windows: an ordinary one, so snapping and shadows work, but with its frame hidden because Marko draws its own title bar.
#include "../window.h"
#include "../../paths.h"
#include "win.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <utility>

#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

namespace {

constexpr WORD kIconResource = 1;
constexpr DWORD kStyle = WS_OVERLAPPEDWINDOW;
constexpr float kUsualDpi = USER_DEFAULT_SCREEN_DPI;
constexpr UINT_PTR kModalTimer = 1;
constexpr UINT kModalFrameMs = 15;
constexpr DWORD kDefaultRefreshRate = 60;

bool is_down(int key) { return GetKeyState(key) < 0; }
bool alt_gr() { return is_down(VK_RMENU) && is_down(VK_CONTROL); } // arrives as Ctrl+Alt

Modifiers modifiers() {
    const bool composing = alt_gr();
    return {.shift = is_down(VK_SHIFT), .ctrl = is_down(VK_CONTROL) && !composing, .alt = is_down(VK_MENU) && !composing,
            .super = is_down(VK_LWIN) || is_down(VK_RWIN), .caps = (GetKeyState(VK_CAPITAL) & 1) != 0, .level3 = composing};
}

char32_t special_key(WPARAM key) {
    switch (key) {
        case VK_ESCAPE: return kKeyEscape;
        case VK_RETURN: return kKeyReturn;
        case VK_BACK: return kKeyBackspace;
        case VK_TAB: return kKeyTab;
        case VK_HOME: return kKeyHome;
        case VK_END: return kKeyEnd;
        case VK_PRIOR: return kKeyPageUp;
        case VK_NEXT: return kKeyPageDown;
        case VK_LEFT: return kKeyLeft;
        case VK_RIGHT: return kKeyRight;
        case VK_UP: return kKeyUp;
        case VK_DOWN: return kKeyDown;
        case VK_F3: return kKeyF3;
        case VK_DELETE: return kKeyDelete;
        case VK_INSERT: return kKeyInsert;
        default: return kKeyNone;
    }
}

// What the key would type without Ctrl, so shortcuts follow the keyboard layout.
char32_t letter_of_shortcut(WPARAM key, LPARAM details) {
    constexpr UINT kKeepDeadKeys = 4;
    BYTE state[256] = {};
    if (!GetKeyboardState(state)) return kKeyNone;
    for (const int held : {VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU}) state[held] = 0;
    wchar_t typed[4] = {};
    return ToUnicode((UINT)key, (UINT)(details >> 16 & 0xFF), state, typed, (int)std::size(typed), kKeepDeadKeys) == 1 && typed[0] >= L' ' ? (char32_t)typed[0] : (char32_t)kKeyNone;
}

const wchar_t *cursor_name(Cursor cursor) {
    switch (cursor) {
        case Cursor::Pointer: return IDC_HAND;
        case Cursor::Text: return IDC_IBEAM;
        case Cursor::ResizeN: case Cursor::ResizeS: return IDC_SIZENS;
        case Cursor::ResizeE: case Cursor::ResizeW: case Cursor::ResizeColumn: return IDC_SIZEWE;
        case Cursor::ResizeNE: case Cursor::ResizeSW: return IDC_SIZENESW;
        case Cursor::ResizeNW: case Cursor::ResizeSE: return IDC_SIZENWSE;
        default: return IDC_ARROW;
    }
}

WPARAM border_at(uint32_t edges) {
    switch (edges) {
        case kEdgeLeft: return HTLEFT;
        case kEdgeRight: return HTRIGHT;
        case kEdgeTop: return HTTOP;
        case kEdgeBottom: return HTBOTTOM;
        case kEdgeTop | kEdgeLeft: return HTTOPLEFT;
        case kEdgeTop | kEdgeRight: return HTTOPRIGHT;
        case kEdgeBottom | kEdgeLeft: return HTBOTTOMLEFT;
        case kEdgeBottom | kEdgeRight: return HTBOTTOMRIGHT;
        default: return HTNOWHERE;
    }
}

// Another program may be using the clipboard for a moment.
class Clipboard {
public:
    explicit Clipboard(HWND window) {
        constexpr int kAttempts = 10;
        constexpr DWORD kPauseMs = 10;
        for (int i = 0; i < kAttempts && !(open_ = OpenClipboard(window)); i++) Sleep(kPauseMs);
    }
    ~Clipboard() { if (open_) CloseClipboard(); }
    explicit operator bool() const { return open_; }

    void put(UINT format, const void *data, size_t size) {
        const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
        if (!memory) return;
        memcpy(GlobalLock(memory), data, size);
        GlobalUnlock(memory);
        if (!SetClipboardData(format, memory)) GlobalFree(memory); // otherwise it belongs to Windows now
    }
    void put_text(const std::wstring &text) { put(CF_UNICODETEXT, text.c_str(), (text.size() + 1) * sizeof(wchar_t)); }

private:
    bool open_ = false;
};

UINT drop_effect_format() {
    static const UINT format = RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT); // tells whether files were cut or copied
    return format;
}

class WindowsWindow final : public Window {
public:
    ~WindowsWindow() override {
        if (window_) DestroyWindow(window_);
        release_buffer();
    }

    bool open(const std::string &title, const WindowSize &size, std::string &error) override;
    bool wait(int timeout_ms, std::span<Waitable> others) override;
    bool next_event(Event &out) override;

    bool can_draw() const override { return !frame_pending_ && !IsIconic(window_); }
    bool begin_frame(Canvas &canvas) override;
    void end_frame() override;

    int width() const override { return width_; }
    int height() const override { return height_; }
    float scale() const override { return (float)GetDpiForWindow(window_) / kUsualDpi; }
    bool maximized() const override { return shown_ ? IsZoomed(window_) : opens_maximized_; }
    WindowSize size_to_restore() const override;

    void set_title(const std::string &title) override { SetWindowTextW(window_, wide(title).c_str()); }
    void set_cursor(Cursor cursor) override { if (cursor != cursor_) SetCursor(LoadCursorW(nullptr, cursor_name(cursor_ = cursor))); }
    void start_move() override { dragged_border_ = HTCAPTION; }
    void start_resize(uint32_t edges) override { dragged_border_ = border_at(edges); }
    void toggle_maximized() override { ShowWindow(window_, maximized() ? SW_RESTORE : SW_MAXIMIZE); }
    void minimize() override { ShowWindow(window_, SW_MINIMIZE); }

    void copy_text(std::string text) override;
    void copy_files(const CopiedFiles &files) override;
    std::string clipboard_text() override;
    bool has_clipboard_text() const override { return IsClipboardFormatAvailable(CF_UNICODETEXT); }
    CopiedFiles clipboard_files() override;

private:
    static LRESULT CALLBACK receive(HWND window, UINT message, WPARAM w, LPARAM l);
    LRESULT handle(UINT message, WPARAM w, LPARAM l);
    bool take_request(const COPYDATASTRUCT &request);
    void drag_border();
    void push(Event event) { events_.push_back(std::move(event)); }
    void push_resize();
    void push_pointer(Event::Kind kind, LPARAM position, uint32_t button = 0);
    void push_scroll(WPARAM w, LPARAM l, bool horizontal);
    bool press_key(WPARAM key, LPARAM details);
    void type(wchar_t unit);
    void paint(HDC target) const;
    void release_buffer();
    void start_frame_timer();

    HWND window_ = nullptr;
    std::deque<Event> events_;
    int width_ = 0, height_ = 0;
    Cursor cursor_ = Cursor::Default;
    WPARAM dragged_border_ = HTNOWHERE; // the user started to drag it; handed to Windows in the next `wait`
    bool in_wait_ = false, in_modal_loop_ = false, shown_ = false, opens_maximized_ = false, tracks_leaving_ = false;
    wchar_t high_surrogate_ = 0;

    HDC buffer_dc_ = nullptr;
    HBITMAP buffer_ = nullptr;
    uint32_t *pixels_ = nullptr;
    int buffer_w_ = 0, buffer_h_ = 0;

    Handle frame_timer_;
    bool frame_pending_ = false;
};

// ---- Messages ----

LRESULT CALLBACK WindowsWindow::receive(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_NCCREATE) {
        auto *self = static_cast<WindowsWindow *>(reinterpret_cast<const CREATESTRUCTW *>(l)->lpCreateParams);
        self->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto *self = reinterpret_cast<WindowsWindow *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    return self ? self->handle(message, w, l) : DefWindowProcW(window, message, w, l);
}

LRESULT WindowsWindow::handle(UINT message, WPARAM w, LPARAM l) {
    switch (message) {
        case WM_NCCALCSIZE: { // the whole window is ours; a maximized one reaches over the edges of the screen by the width of its frame
            if (!w || !IsZoomed(window_)) return 0;
            const UINT dpi = GetDpiForWindow(window_);
            const int frame = GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
            InflateRect(&reinterpret_cast<NCCALCSIZE_PARAMS *>(l)->rgrc[0], -GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) - frame, -GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) - frame);
            return 0;
        }
        case WM_NCHITTEST: return HTCLIENT;
        case WM_NCACTIVATE: return DefWindowProcW(window_, message, w, -1); // without drawing a frame
        case WM_GETMINMAXINFO: {
            const float dpi_scale = scale();
            reinterpret_cast<MINMAXINFO *>(l)->ptMinTrackSize = {(LONG)(kMinLogicalWidth * dpi_scale), (LONG)(kMinLogicalHeight * dpi_scale)};
            return 0;
        }
        case WM_DPICHANGED: {
            const RECT &r = *reinterpret_cast<const RECT *>(l);
            SetWindowPos(window_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
            push_resize();
            return 0;
        }
        case WM_SIZE:
            if (w == SIZE_MINIMIZED) return 0;
            width_ = std::max<int>(LOWORD(l), 1);
            height_ = std::max<int>(HIWORD(l), 1);
            push_resize();
            if (in_modal_loop_ && callbacks_.run_once) { frame_pending_ = false; callbacks_.run_once(); }
            return 0;
        case WM_ENTERSIZEMOVE:
            in_modal_loop_ = in_wait_;
            SetTimer(window_, kModalTimer, kModalFrameMs, nullptr);
            return 0;
        case WM_EXITSIZEMOVE:
            in_modal_loop_ = false;
            KillTimer(window_, kModalTimer);
            return 0;
        case WM_TIMER: if (in_modal_loop_ && callbacks_.run_once) { frame_pending_ = false; callbacks_.run_once(); } return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT area;
            paint(BeginPaint(window_, &area));
            EndPaint(window_, &area);
            return 0;
        }
        case WM_COPYDATA: return take_request(*reinterpret_cast<const COPYDATASTRUCT *>(l));
        case WM_CLOSE: push({.kind = Event::Kind::Close}); return 0;
        case WM_QUERYENDSESSION: return !in_wait_ || !callbacks_.quit || callbacks_.quit();
        case WM_SETFOCUS: push({.kind = Event::Kind::FocusGained}); return 0;
        case WM_KILLFOCUS: push({.kind = Event::Kind::FocusLost}); return 0;

        case WM_SETCURSOR:
            if (LOWORD(l) != HTCLIENT) break;
            SetCursor(LoadCursorW(nullptr, cursor_name(cursor_)));
            return TRUE;
        case WM_MOUSEMOVE:
            if (!tracks_leaving_) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
                tracks_leaving_ = TrackMouseEvent(&track);
            }
            push_pointer(Event::Kind::PointerMove, l);
            return 0;
        case WM_MOUSELEAVE: tracks_leaving_ = false; push({.kind = Event::Kind::PointerLeave}); return 0;
        case WM_LBUTTONDOWN: SetCapture(window_); push_pointer(Event::Kind::PointerDown, l, kLeftButton); return 0;
        case WM_LBUTTONUP: ReleaseCapture(); push_pointer(Event::Kind::PointerUp, l, kLeftButton); return 0;
        case WM_RBUTTONDOWN: push_pointer(Event::Kind::PointerDown, l, kRightButton); return 0;
        case WM_RBUTTONUP: push_pointer(Event::Kind::PointerUp, l, kRightButton); return 0;
        case WM_MBUTTONDOWN: push_pointer(Event::Kind::PointerDown, l, kMiddleButton); return 0;
        case WM_MBUTTONUP: push_pointer(Event::Kind::PointerUp, l, kMiddleButton); return 0;
        case WM_XBUTTONDOWN: push_pointer(Event::Kind::PointerDown, l, GET_XBUTTON_WPARAM(w) == XBUTTON1 ? kSideButton : kExtraButton); return TRUE;
        case WM_XBUTTONUP: push_pointer(Event::Kind::PointerUp, l, GET_XBUTTON_WPARAM(w) == XBUTTON1 ? kSideButton : kExtraButton); return TRUE;
        case WM_MOUSEWHEEL: push_scroll(w, l, false); return 0;
        case WM_MOUSEHWHEEL: push_scroll(w, l, true); return TRUE;

        case WM_KEYDOWN: press_key(w, l); return 0;
        case WM_SYSKEYDOWN: if (w != VK_F4 && press_key(w, l)) return 0; break; // Alt+F4 closes the window
        case WM_CHAR: type((wchar_t)w); return 0;
        case WM_SYSCHAR: if (w == L' ') break; return 0; // Alt+Space opens the window menu; anything else would only beep
        case WM_SYSCOMMAND: if ((w & 0xFFF0) == SC_KEYMENU && l != L' ') return 0; break; // Alt alone would look for a menu bar
        default: break;
    }
    return DefWindowProcW(window_, message, w, l);
}

// From a later call of Marko, which has allowed this one to come to the front.
bool WindowsWindow::take_request(const COPYDATASTRUCT &request) {
    if (request.dwData != kOpenRequest) return false;
    if (request.cbData > 0) push({.kind = Event::Kind::OpenFile, .path = std::string(static_cast<const char *>(request.lpData), request.cbData)});
    if (!shown_) return true; // `end_frame` will show it
    if (IsIconic(window_)) ShowWindow(window_, SW_RESTORE);
    SetForegroundWindow(window_);
    return true;
}

void WindowsWindow::push_resize() {
    if (events_.empty() || events_.back().kind != Event::Kind::Resize) push({.kind = Event::Kind::Resize});
}

void WindowsWindow::push_pointer(Event::Kind kind, LPARAM position, uint32_t button) {
    Event event{.kind = kind, .x = (float)GET_X_LPARAM(position), .y = (float)GET_Y_LPARAM(position), .button = button, .time_ms = (uint32_t)GetMessageTime(), .mods = modifiers()};
    if (kind == Event::Kind::PointerMove && !events_.empty() && events_.back().kind == kind) events_.back() = std::move(event);
    else push(std::move(event));
}

void WindowsWindow::push_scroll(WPARAM w, LPARAM l, bool horizontal) {
    POINT at{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; // on the screen, unlike other pointer messages
    ScreenToClient(window_, &at);
    const int turned = GET_WHEEL_DELTA_WPARAM(w);
    const float notches = (float)turned / WHEEL_DELTA;
    const bool fine = turned % WHEEL_DELTA != 0; // touchpads and freely turning wheels
    constexpr float kFinePixelsPerNotch = 53;    // a touchpad then moves as far as in other programs
    push({.kind = Event::Kind::Scroll, .x = (float)at.x, .y = (float)at.y, .delta = (horizontal ? notches : -notches) * (fine ? kFinePixelsPerNotch : kWheelStep), .smooth_device = fine, .horizontal = horizontal, .mods = modifiers()});
}

// Letters without Ctrl arrive as WM_CHAR, after dead keys and input methods have been applied.
bool WindowsWindow::press_key(WPARAM key, LPARAM details) {
    const Modifiers mods = modifiers();
    char32_t pressed = special_key(key);
    if (!pressed && mods.ctrl) pressed = letter_of_shortcut(key, details);
    if (pressed) push({.kind = Event::Kind::Key, .time_ms = (uint32_t)GetMessageTime(), .key = pressed, .mods = mods});
    return pressed != kKeyNone;
}

void WindowsWindow::type(wchar_t unit) {
    if (IS_HIGH_SURROGATE(unit)) { high_surrogate_ = unit; return; }
    char32_t key = unit;
    if (IS_LOW_SURROGATE(unit)) {
        if (!high_surrogate_) return;
        key = 0x10000 + (((char32_t)high_surrogate_ - HIGH_SURROGATE_START) << 10) + (unit - LOW_SURROGATE_START);
    }
    high_surrogate_ = 0;
    constexpr char32_t kDeleteCharacter = 0x7F;
    if (key < ' ' || key == kDeleteCharacter || modifiers().ctrl) return; // press_key has seen these
    push({.kind = Event::Kind::Key, .time_ms = (uint32_t)GetMessageTime(), .key = key, .mods = {.shift = is_down(VK_SHIFT)}});
}

bool WindowsWindow::next_event(Event &out) {
    if (events_.empty()) return false;
    out = std::move(events_.front());
    events_.pop_front();
    return true;
}

// ---- Event loop ----

bool WindowsWindow::open(const std::string &title, const WindowSize &size, std::string &error) {
    const HINSTANCE program = GetModuleHandleW(nullptr);
    WNDCLASSEXW kind{};
    kind.cbSize = sizeof(kind);
    kind.lpfnWndProc = receive;
    kind.hInstance = program;
    kind.hIcon = LoadIconW(program, MAKEINTRESOURCEW(kIconResource));
    kind.lpszClassName = kWindowClass;
    RegisterClassExW(&kind);
    if (!CreateWindowExW(0, kWindowClass, wide(title).c_str(), kStyle, CW_USEDEFAULT, CW_USEDEFAULT, size.width, size.height, nullptr, nullptr, program, this)) {
        error = "cannot open a window: " + last_windows_error().message();
        return false;
    }
    const MARGINS shadow{0, 0, 1, 0}; // Windows only draws a shadow around windows that have some frame left
    DwmExtendFrameIntoClientArea(window_, &shadow);

    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT &free = monitor.rcWork;
    const int w = std::min((int)std::lround((float)size.width * scale()), (int)(free.right - free.left)), h = std::min((int)std::lround((float)size.height * scale()), (int)(free.bottom - free.top));
    SetWindowPos(window_, nullptr, free.left + (free.right - free.left - w) / 2, free.top + (free.bottom - free.top - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    RECT inside;
    GetClientRect(window_, &inside); // WM_SIZE only comes once the window is shown, which waits for the first frame
    opens_maximized_ = size.maximized;
    if (opens_maximized_) inside = {0, 0, free.right - free.left, free.bottom - free.top}; // so the first frame already has the final size
    width_ = std::max<int>(inside.right, 1);
    height_ = std::max<int>(inside.bottom, 1);
    frame_timer_ = Handle(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_MANUAL_RESET | CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));
    if (!frame_timer_) frame_timer_ = Handle(CreateWaitableTimerW(nullptr, TRUE, nullptr));
    return true;
}

WindowSize WindowsWindow::size_to_restore() const {
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    GetWindowPlacement(window_, &placement);
    const RECT &normal = placement.rcNormalPosition;
    const bool minimized_from_maximized = IsIconic(window_) && (placement.flags & WPF_RESTORETOMAXIMIZED);
    return {.width = (int)std::lround((float)(normal.right - normal.left) / scale()), .height = (int)std::lround((float)(normal.bottom - normal.top) / scale()), .maximized = maximized() || minimized_from_maximized};
}

// Windows keeps control until the button is released, and calls back for drawing meanwhile.
void WindowsWindow::drag_border() {
    const WPARAM border = std::exchange(dragged_border_, (WPARAM)HTNOWHERE);
    if (border == HTNOWHERE || !is_down(VK_LBUTTON)) return;
    POINT at;
    GetCursorPos(&at);
    ReleaseCapture();
    SendMessageW(window_, WM_NCLBUTTONDOWN, border, MAKELPARAM(at.x, at.y));
}

bool WindowsWindow::wait(int timeout_ms, std::span<Waitable> others) {
    in_wait_ = true;
    drag_border();
    std::vector<HANDLE> handles;
    for (const Waitable &other : others) if (other.handle != kNoHandle) handles.push_back((HANDLE)other.handle);
    if (frame_pending_) handles.push_back(frame_timer_.get());
    const DWORD timeout = !events_.empty() ? 0 : timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms;
    MsgWaitForMultipleObjectsEx((DWORD)handles.size(), handles.data(), timeout, QS_ALLINPUT, MWMO_ALERTABLE | MWMO_INPUTAVAILABLE); // alertable: for FileWatch
    for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    const auto signaled = [](HANDLE handle) { return WaitForSingleObject(handle, 0) == WAIT_OBJECT_0; };
    for (Waitable &other : others) other.ready = other.handle != kNoHandle && signaled((HANDLE)other.handle);
    if (frame_pending_ && signaled(frame_timer_.get())) frame_pending_ = false;
    in_wait_ = false;
    return true;
}

// ---- Drawing ----

void WindowsWindow::release_buffer() {
    if (buffer_dc_) DeleteDC(buffer_dc_);
    if (buffer_) DeleteObject(buffer_);
    buffer_dc_ = nullptr;
    buffer_ = nullptr;
    pixels_ = nullptr;
}

bool WindowsWindow::begin_frame(Canvas &canvas) {
    if (!pixels_ || buffer_w_ != width_ || buffer_h_ != height_) {
        release_buffer();
        BITMAPINFO format{};
        format.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = width_, .biHeight = -height_, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB}; // negative: top row first
        void *memory = nullptr;
        buffer_ = CreateDIBSection(nullptr, &format, DIB_RGB_COLORS, &memory, nullptr, 0);
        if (!buffer_) return false;
        buffer_dc_ = CreateCompatibleDC(nullptr);
        SelectObject(buffer_dc_, buffer_);
        pixels_ = static_cast<uint32_t *>(memory);
        buffer_w_ = width_;
        buffer_h_ = height_;
    }
    GdiFlush(); // Windows may still be reading the last frame
    canvas = {.pixels = pixels_, .width = buffer_w_, .height = buffer_h_};
    canvas.reset_clip();
    return true;
}

void WindowsWindow::paint(HDC target) const {
    if (pixels_) BitBlt(target, 0, 0, buffer_w_, buffer_h_, buffer_dc_, 0, 0, SRCCOPY);
}

void WindowsWindow::end_frame() {
    if (!shown_) { // only now, so it does not appear empty
        shown_ = true;
        ShowWindow(window_, opens_maximized_ ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
        SetForegroundWindow(window_);
    }
    const HDC target = GetDC(window_);
    paint(target);
    start_frame_timer();
    ReleaseDC(window_, target);
}

void WindowsWindow::start_frame_timer() {
    constexpr LONGLONG kTimerUnitsPerSecond = 10'000'000;
    DEVMODEW screen{};
    screen.dmSize = sizeof(screen);
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor);
    const bool known = EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &screen) && screen.dmDisplayFrequency > 1;
    LARGE_INTEGER due;
    due.QuadPart = -kTimerUnitsPerSecond / (LONGLONG)(known ? screen.dmDisplayFrequency : kDefaultRefreshRate); // negative: from now on
    frame_pending_ = SetWaitableTimer(frame_timer_.get(), &due, 0, nullptr, nullptr, FALSE);
}

// ---- Clipboard ----

void WindowsWindow::copy_text(std::string text) {
    if (text.empty()) return;
    std::wstring lines; // other programs expect Windows line ends
    for (const wchar_t c : wide(text)) {
        if (c == L'\n' && !lines.ends_with(L'\r')) lines += L'\r';
        lines += c;
    }
    Clipboard clipboard(window_);
    if (!clipboard) return;
    EmptyClipboard();
    clipboard.put_text(lines);
}

void WindowsWindow::copy_files(const CopiedFiles &files) {
    std::wstring list, lines;
    for (const std::string &path : files.paths) {
        list += native_path(path) + L'\0';
        lines += (lines.empty() ? L"" : L"\r\n") + native_path(path);
    }
    list += L'\0';
    DROPFILES header{};
    header.pFiles = sizeof(header);
    header.fWide = TRUE;
    std::string dropped(reinterpret_cast<const char *>(&header), sizeof(header));
    dropped.append(reinterpret_cast<const char *>(list.data()), list.size() * sizeof(wchar_t));
    const DWORD effect = files.cut ? DROPEFFECT_MOVE : DROPEFFECT_COPY;
    Clipboard clipboard(window_);
    if (!clipboard) return;
    EmptyClipboard();
    clipboard.put(CF_HDROP, dropped.data(), dropped.size());
    clipboard.put(drop_effect_format(), &effect, sizeof(effect));
    clipboard.put_text(lines);
}

std::string WindowsWindow::clipboard_text() {
    const Clipboard clipboard(window_);
    const HANDLE memory = clipboard ? GetClipboardData(CF_UNICODETEXT) : nullptr;
    const auto *text = memory ? static_cast<const wchar_t *>(GlobalLock(memory)) : nullptr;
    if (!text) return {};
    std::string out = narrow({text, wcsnlen(text, GlobalSize(memory) / sizeof(wchar_t))});
    GlobalUnlock(memory);
    return out;
}

CopiedFiles WindowsWindow::clipboard_files() {
    CopiedFiles files;
    const Clipboard clipboard(window_);
    const auto dropped = clipboard ? static_cast<HDROP>(GetClipboardData(CF_HDROP)) : nullptr;
    if (!dropped) return files;
    for (UINT i = 0; i < DragQueryFileW(dropped, UINT_MAX, nullptr, 0); i++) {
        std::wstring path(DragQueryFileW(dropped, i, nullptr, 0) + 1, L'\0');
        path.resize(DragQueryFileW(dropped, i, path.data(), (UINT)path.size()));
        files.paths.push_back(portable_path(path));
    }
    if (const HANDLE memory = GetClipboardData(drop_effect_format())) {
        if (const auto *effect = static_cast<const DWORD *>(GlobalLock(memory))) files.cut = (*effect & DROPEFFECT_MOVE) != 0;
        GlobalUnlock(memory);
    }
    return files;
}

} // namespace

std::unique_ptr<Window> make_window() { return std::make_unique<WindowsWindow>(); }
