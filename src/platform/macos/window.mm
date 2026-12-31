// The window on macOS: AppKit draws the frame and the three buttons, Marko everything else, into memory it shares with the window server.
#include "../window.h"
#include "../../clock.h"

// MacTypes.h declares a global Rect that clashes with the one in canvas.h, so it gets another name here.
#define Rect MacTypesRect
#import <Cocoa/Cocoa.h>
#import <IOSurface/IOSurface.h>
#import <QuartzCore/QuartzCore.h>
#undef Rect

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <utility>
#include <vector>

#include <poll.h>
#include <sys/event.h>
#include <unistd.h>

namespace {
class MacWindow;
}

@interface MarkoView : NSView <NSTextInputClient>
@property(nonatomic, assign) MacWindow *owner;
@property(nonatomic, assign) NSUInteger composing; // length of the text an input method or dead key has not finished
@end

@interface MarkoDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property(nonatomic, assign) MacWindow *owner;
@end

namespace {

constexpr float kButtonsWidth = 72; // of the close, minimize and zoom buttons
constexpr int kSurfaceAlignment = 16; // pixels; the graphics hardware wants rows of whole 64 byte units
constexpr NSInteger kUsualRefreshRate = 60;
constexpr int64_t kSpareBufferMs = 1000; // without a new frame, until the buffer that is not shown is freed
constexpr float kWheelStepsPerNotch = 3; // a slow notch arrives as about this many lines
NSString *const kCutType = @"com.seanpedersen.marko.cut"; // the Finder only knows copying

enum KeyCode : unsigned short {
    kCodeF = 3, kCodeReturn = 36, kCodeTab = 48, kCodeBackspace = 51, kCodeEscape = 53, kCodeEnter = 76, kCodeF3 = 99, kCodeHome = 115, kCodePageUp = 116,
    kCodeDelete = 117, kCodeEnd = 119, kCodePageDown = 121, kCodeLeft = 123, kCodeRight = 124, kCodeDown = 125, kCodeUp = 126,
};

char32_t special_key(unsigned short code) {
    switch (code) {
        case kCodeReturn: case kCodeEnter: return kKeyReturn;
        case kCodeTab: return kKeyTab;
        case kCodeBackspace: return kKeyBackspace;
        case kCodeEscape: return kKeyEscape;
        case kCodeF3: return kKeyF3;
        case kCodeHome: return kKeyHome;
        case kCodeEnd: return kKeyEnd;
        case kCodePageUp: return kKeyPageUp;
        case kCodePageDown: return kKeyPageDown;
        case kCodeDelete: return kKeyDelete;
        case kCodeLeft: return kKeyLeft;
        case kCodeRight: return kKeyRight;
        case kCodeUp: return kKeyUp;
        case kCodeDown: return kKeyDown;
        default: return kKeyNone;
    }
}

// What Mac users expect from the arrow keys, in terms of the keys that do the same elsewhere.
KeyPress translated(char32_t key, NSEventModifierFlags flags) {
    const bool command = flags & NSEventModifierFlagCommand, option = flags & NSEventModifierFlagOption, control = flags & NSEventModifierFlagControl;
    Modifiers mods{.shift = (flags & NSEventModifierFlagShift) != 0, .ctrl = command, .alt = option};
    const bool sideways = key == kKeyLeft || key == kKeyRight, upright = key == kKeyUp || key == kKeyDown;
    if (control && option && (sideways || upright)) return {key, {.shift = mods.shift, .alt = true}};              // rows and columns of tables
    if (command && sideways) return {key == kKeyLeft ? kKeyHome : kKeyEnd, {.shift = mods.shift}};                 // edges of the line
    if (command && upright) return {key == kKeyUp ? kKeyHome : kKeyEnd, {.shift = mods.shift, .ctrl = true}};      // edges of the document
    if (option && (sideways || key == kKeyBackspace)) return {key, {.shift = mods.shift, .ctrl = true}};           // by words
    if (key == kKeyTab && control) mods.ctrl = true;                                                               // next tab
    return {key, mods};
}

NSString *text_of(std::string_view utf8) { return [[NSString alloc] initWithBytes:utf8.data() length:utf8.size() encoding:NSUTF8StringEncoding] ?: @""; }

NSCursor *system_cursor(Cursor cursor) {
    switch (cursor) {
        case Cursor::Pointer: return NSCursor.pointingHandCursor;
        case Cursor::Text: return NSCursor.IBeamCursor;
        case Cursor::ResizeColumn: case Cursor::ResizeE: case Cursor::ResizeW: return NSCursor.resizeLeftRightCursor;
        case Cursor::ResizeN: case Cursor::ResizeS: return NSCursor.resizeUpDownCursor;
        default: return NSCursor.arrowCursor;
    }
}

void add_item(NSMenu *menu, NSString *title, SEL action, NSString *key) { [menu addItemWithTitle:title action:action keyEquivalent:key]; }

// Only what belongs to every Mac program; all other shortcuts reach the view.
void add_menus() {
    NSMenu *bar = [NSMenu new], *program = [NSMenu new], *window = [[NSMenu alloc] initWithTitle:@"Window"];
    add_item(program, @"About Marko", @selector(orderFrontStandardAboutPanel:), @"");
    [program addItem:NSMenuItem.separatorItem];
    add_item(program, @"Hide Marko", @selector(hide:), @"h");
    add_item(program, @"Show All", @selector(unhideAllApplications:), @"");
    [program addItem:NSMenuItem.separatorItem];
    add_item(program, @"Quit Marko", @selector(terminate:), @"q");
    add_item(window, @"Minimize", @selector(performMiniaturize:), @"m");
    add_item(window, @"Zoom", @selector(performZoom:), @"");
    for (NSMenu *menu in @[program, window]) {
        NSMenuItem *item = [NSMenuItem new];
        item.submenu = menu;
        [bar addItem:item];
    }
    NSApp.mainMenu = bar;
    NSApp.windowsMenu = window;
}

class MacWindow final : public Window {
public:
    ~MacWindow() override;

    bool open(const std::string &title, const WindowSize &size, std::string &error) override;
    bool wait(int timeout_ms, std::span<Waitable> others) override;
    bool next_event(Event &out) override;

    bool can_draw() const override { return !frame_pending_ && !window_.miniaturized; }
    bool begin_frame(Canvas &canvas) override;
    void end_frame() override;

    int width() const override { return width_; }
    int height() const override { return height_; }
    float scale() const override { return (float)window_.backingScaleFactor; }
    bool maximized() const override { return window_.zoomed || (window_.styleMask & NSWindowStyleMaskFullScreen) != 0; }
    WindowSize size_to_restore() const override;
    float system_buttons_width() const override { return kButtonsWidth; }
    void set_title_bar_height(float height) override { title_bar_height_ = height; place_buttons(); }

    void set_title(const std::string &title) override { window_.title = text_of(title); place_buttons(); }
    void set_cursor(Cursor cursor) override { if (cursor != cursor_) { cursor_ = cursor; show_cursor(); } }
    void start_move() override { starts_move_ = true; }
    void start_resize(uint32_t) override {} // AppKit handles the edges
    void toggle_maximized() override { [window_ performZoom:nil]; }
    void minimize() override { [window_ performMiniaturize:nil]; }
    void activate(const std::string &) override;

    void copy_text(std::string text) override;
    void copy_files(const CopiedFiles &files) override;
    std::string clipboard_text() override;
    bool has_clipboard_text() const override { return [NSPasteboard.generalPasteboard availableTypeFromArray:@[NSPasteboardTypeString]] != nil; }
    CopiedFiles clipboard_files() override;

    // Called by the view and the delegate.
    void push(Event event) { events_.push_back(std::move(event)); }
    void push_key(char32_t key, const Modifiers &mods) { push({.kind = Event::Kind::Key, .key = key, .mods = mods}); }
    void push_pointer(Event::Kind kind, NSEvent *event, uint32_t button = 0);
    void push_scroll(NSEvent *event);
    void size_changed();
    void place_buttons();
    void remember_floating_size() { if (!maximized()) floating_size_ = view_.frame.size; }
    void show_cursor() const { [system_cursor(cursor_) set]; }
    bool quit() { return in_wait_ && callbacks_.quit && callbacks_.quit(); }

private:
    struct Buffer { IOSurfaceRef surface = nullptr; int w = 0, h = 0; };

    void listen_to(std::span<Waitable> others);
    NSPoint position_of(NSEvent *event) const;
    void limit_wait(int &timeout_ms, int64_t due_ms) const;
    void free_spare_buffer();
    static void release(Buffer &buffer) { if (buffer.surface) CFRelease(buffer.surface); buffer = {}; }

    NSWindow *window_ = nil;
    MarkoView *view_ = nil;
    MarkoDelegate *delegate_ = nil;
    NSEvent *last_press_ = nil; // moving the window continues from it
    std::deque<Event> events_;
    int width_ = 0, height_ = 0;
    float title_bar_height_ = 0; // 0: not known yet
    NSSize floating_size_ = NSZeroSize; // from before the window was maximized
    Cursor cursor_ = Cursor::Default;
    bool in_wait_ = false, starts_move_ = false, shown_ = false;

    std::array<Buffer, 2> buffers_;
    Buffer *drawing_ = nullptr;
    const Buffer *showing_ = nullptr;
    bool frame_pending_ = false;
    int64_t frame_due_ms_ = 0;
    bool has_spare_ = false; // a buffer that is not shown
    int64_t spare_due_ms_ = 0;

    int queue_ = -1; // a kqueue with the file descriptors to wait for
    CFFileDescriptorRef queue_watch_ = nullptr;
};

} // namespace

// ---- View ----

@implementation MarkoView

- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (BOOL)wantsUpdateLayer { return YES; }
- (void)updateLayer {} // `end_frame` sets the contents

- (void)setFrameSize:(NSSize)size {
    [super setFrameSize:size];
    if (self.owner) self.owner->size_changed();
}
- (void)viewDidChangeBackingProperties {
    [super viewDidChangeBackingProperties];
    if (self.owner) self.owner->size_changed();
}

- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea *area in self.trackingAreas.copy) [self removeTrackingArea:area];
    const NSTrackingAreaOptions options = NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingCursorUpdate | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect;
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:options owner:self userInfo:nil]];
}
- (void)cursorUpdate:(NSEvent *)event { self.owner->show_cursor(); }

- (void)mouseMoved:(NSEvent *)event { self.owner->push_pointer(Event::Kind::PointerMove, event); }
- (void)mouseDragged:(NSEvent *)event { self.owner->push_pointer(Event::Kind::PointerMove, event); }
- (void)mouseEntered:(NSEvent *)event { self.owner->push_pointer(Event::Kind::PointerMove, event); }
- (void)mouseExited:(NSEvent *)event { self.owner->push({.kind = Event::Kind::PointerLeave}); }
- (void)mouseDown:(NSEvent *)event {
    const bool secondary = event.modifierFlags & NSEventModifierFlagControl; // Control+click, for mice with one button
    self.owner->push_pointer(Event::Kind::PointerDown, event, secondary ? kRightButton : kLeftButton);
}
- (void)mouseUp:(NSEvent *)event { self.owner->push_pointer(Event::Kind::PointerUp, event, kLeftButton); }
- (void)rightMouseDown:(NSEvent *)event { self.owner->push_pointer(Event::Kind::PointerDown, event, kRightButton); }
- (void)rightMouseUp:(NSEvent *)event { self.owner->push_pointer(Event::Kind::PointerUp, event, kRightButton); }
- (void)otherMouseDown:(NSEvent *)event { self.owner->push_pointer(Event::Kind::PointerDown, event, kMiddleButton + (uint32_t)std::clamp<NSInteger>(event.buttonNumber - 2, 0, 2)); }
- (void)otherMouseUp:(NSEvent *)event { self.owner->push_pointer(Event::Kind::PointerUp, event, kMiddleButton + (uint32_t)std::clamp<NSInteger>(event.buttonNumber - 2, 0, 2)); }
- (void)scrollWheel:(NSEvent *)event { self.owner->push_scroll(event); }

- (void)keyDown:(NSEvent *)event {
    const NSEventModifierFlags flags = event.modifierFlags;
    const char32_t special = self.composing ? (char32_t)kKeyNone : special_key(event.keyCode);
    if (special) {
        const KeyPress press = translated(special, flags);
        return self.owner->push_key(press.key, press.mods);
    }
    if (!(flags & NSEventModifierFlagCommand)) return [self interpretKeyEvents:@[event]]; // calls insertText below
    const bool shift = flags & NSEventModifierFlagShift;
    if (event.keyCode == kCodeF && (flags & NSEventModifierFlagOption)) return self.owner->push_key('h', {.ctrl = true}); // replace; Command+H hides the program
    NSString *typed = [event charactersByApplyingModifiers:shift ? NSEventModifierFlagShift : 0];
    if (typed.length == 0) return;
    const unichar letter = [typed characterAtIndex:0];
    if (letter == '[' || letter == ']') return self.owner->push_key(letter == '[' ? kKeyLeft : kKeyRight, {.alt = true}); // back and forward
    if (letter >= ' ' && letter < NSUpArrowFunctionKey) self.owner->push_key(letter, {.shift = shift, .ctrl = true});
}

// NSTextInputClient: only finished text reaches the document.
- (void)insertText:(id)string replacementRange:(NSRange)range {
    self.composing = 0;
    NSString *text = [string isKindOfClass:NSAttributedString.class] ? [string string] : string;
    NSData *characters = [text dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
    for (NSUInteger at = 0; at + sizeof(char32_t) <= characters.length; at += sizeof(char32_t)) {
        char32_t character = 0;
        [characters getBytes:&character range:NSMakeRange(at, sizeof(character))];
        if (character >= ' ' && character != 0x7F) self.owner->push_key(character, {});
    }
}
- (void)setMarkedText:(id)string selectedRange:(NSRange)selected replacementRange:(NSRange)range { self.composing = [string length]; }
- (void)unmarkText { self.composing = 0; }
- (BOOL)hasMarkedText { return self.composing > 0; }
- (NSRange)markedRange { return self.composing ? NSMakeRange(0, self.composing) : NSMakeRange(NSNotFound, 0); }
- (NSRange)selectedRange { return NSMakeRange(0, 0); }
- (NSArray<NSAttributedStringKey> *)validAttributesForMarkedText { return @[]; }
- (NSAttributedString *)attributedSubstringForProposedRange:(NSRange)range actualRange:(NSRangePointer)actual { return nil; }
- (NSUInteger)characterIndexForPoint:(NSPoint)point { return NSNotFound; }
- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actual { // where an input method opens its list
    const NSPoint mouse = NSEvent.mouseLocation;
    return NSMakeRect(mouse.x, mouse.y, 0, 0);
}
- (void)doCommandBySelector:(SEL)selector {} // without this, unused keys beep

@end

// ---- Program and window ----

@implementation MarkoDelegate

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)program {
    return self.owner->quit() ? NSTerminateNow : NSTerminateCancel;
}
- (void)application:(NSApplication *)program openURLs:(NSArray<NSURL *> *)addresses {
    for (NSURL *address in addresses) if (address.fileURL) self.owner->push({.kind = Event::Kind::OpenFile, .path = address.fileSystemRepresentation});
}
- (BOOL)applicationSupportsSecureRestorableState:(NSApplication *)program { return YES; }

- (BOOL)windowShouldClose:(NSWindow *)window {
    self.owner->push({.kind = Event::Kind::Close});
    return NO;
}
- (BOOL)windowShouldZoom:(NSWindow *)window toFrame:(NSRect)frame {
    self.owner->remember_floating_size();
    return YES;
}
- (void)windowWillEnterFullScreen:(NSNotification *)notification { self.owner->remember_floating_size(); }
- (void)windowDidResize:(NSNotification *)notification { self.owner->place_buttons(); }
- (void)windowDidExitFullScreen:(NSNotification *)notification { self.owner->place_buttons(); }
- (void)windowDidBecomeKey:(NSNotification *)notification { self.owner->push({.kind = Event::Kind::FocusGained}); }
- (void)windowDidResignKey:(NSNotification *)notification { self.owner->push({.kind = Event::Kind::FocusLost}); }

@end

namespace {

// ---- Event loop ----

void wake_up(CFFileDescriptorRef, CFOptionFlags, void *) {
    NSEvent *event = [NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0];
    [NSApp postEvent:event atStart:YES];
}

MacWindow::~MacWindow() {
    view_.owner = nullptr;
    window_.delegate = nil;
    NSApp.delegate = nil;
    [window_ close];
    for (Buffer &buffer : buffers_) release(buffer);
    if (queue_watch_) {
        CFFileDescriptorInvalidate(queue_watch_);
        CFRelease(queue_watch_);
    }
    if (queue_ >= 0) close(queue_);
}

bool MacWindow::open(const std::string &title, const WindowSize &size, std::string &error) {
    @autoreleasepool {
        [NSUserDefaults.standardUserDefaults registerDefaults:@{@"ApplePressAndHoldEnabled": @NO}]; // holding a key repeats it
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        delegate_ = [MarkoDelegate new];
        delegate_.owner = this;
        NSApp.delegate = delegate_;
        add_menus();

        const NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView;
        const NSSize free = NSScreen.mainScreen ? NSScreen.mainScreen.visibleFrame.size : NSMakeSize(size.width, size.height); // the last screen may have been larger
        const NSRect content = NSMakeRect(0, 0, std::min<CGFloat>(size.width, free.width), std::min<CGFloat>(size.height, free.height));
        window_ = [[NSWindow alloc] initWithContentRect:content styleMask:style backing:NSBackingStoreBuffered defer:NO];
        if (!window_) { error = "cannot open a window"; return false; }
        window_.colorSpace = NSColorSpace.sRGBColorSpace; // as the frames; otherwise this process converts colors, with megabytes of tables
        window_.releasedWhenClosed = NO;
        window_.titlebarAppearsTransparent = YES;
        window_.titleVisibility = NSWindowTitleHidden;
        window_.tabbingMode = NSWindowTabbingModeDisallowed;
        window_.animationBehavior = NSWindowAnimationBehaviorNone; // there at once, instead of zooming in
        window_.contentMinSize = NSMakeSize(kMinLogicalWidth, kMinLogicalHeight);
        window_.delegate = delegate_;
        [window_ center];
        view_ = [[MarkoView alloc] initWithFrame:content];
        view_.owner = this;
        view_.wantsLayer = YES;
        view_.layer.opaque = YES;
        window_.contentView = view_;
        [window_ makeFirstResponder:view_];
        set_title(title);
        floating_size_ = content.size;
        if (size.maximized) [window_ zoom:nil];
        size_changed();

        queue_ = kqueue();
        CFFileDescriptorContext context{};
        queue_watch_ = CFFileDescriptorCreate(nullptr, queue_, false, wake_up, &context);
        if (!queue_watch_) { error = "cannot wait for files"; return false; }
        CFRunLoopSourceRef source = CFFileDescriptorCreateRunLoopSource(nullptr, queue_watch_, 0);
        CFRunLoopAddSource(CFRunLoopGetMain(), source, kCFRunLoopCommonModes);
        CFRelease(source);
        [NSApp finishLaunching];
    }
    return true;
}

void MacWindow::listen_to(std::span<Waitable> others) {
    std::vector<struct kevent> wanted;
    for (const Waitable &other : others) {
        if (other.handle == kNoHandle) continue;
        struct kevent readable;
        EV_SET(&readable, (uintptr_t)other.handle, EVFILT_READ, EV_ADD | EV_ONESHOT, 0, 0, nullptr);
        wanted.push_back(readable);
    }
    kevent(queue_, wanted.data(), (int)wanted.size(), nullptr, 0, nullptr);
    CFFileDescriptorEnableCallBacks(queue_watch_, kCFFileDescriptorReadCallBack);
}

void MacWindow::limit_wait(int &timeout_ms, int64_t due_ms) const {
    const int until_due = (int)std::max<int64_t>(0, due_ms - now_ms());
    timeout_ms = timeout_ms < 0 ? until_due : std::min(timeout_ms, until_due);
}

bool MacWindow::wait(int timeout_ms, std::span<Waitable> others) {
    @autoreleasepool {
        in_wait_ = true;
        if (std::exchange(starts_move_, false) && last_press_) [window_ performWindowDragWithEvent:last_press_];
        listen_to(others);
        if (frame_pending_) limit_wait(timeout_ms, frame_due_ms_);
        if (has_spare_) limit_wait(timeout_ms, spare_due_ms_);
        NSDate *until = !events_.empty() ? NSDate.distantPast : timeout_ms < 0 ? NSDate.distantFuture : [NSDate dateWithTimeIntervalSinceNow:timeout_ms / 1000.0];
        while (NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:YES]) {
            if (event.type != NSEventTypeApplicationDefined) [NSApp sendEvent:event];
            until = NSDate.distantPast; // only take what is already there
        }
        if (frame_pending_ && now_ms() >= frame_due_ms_) frame_pending_ = false;
        if (has_spare_ && now_ms() >= spare_due_ms_) free_spare_buffer();
        in_wait_ = false;
    }
    std::array<struct kevent, 8> reported;
    const timespec no_time{};
    kevent(queue_, nullptr, 0, reported.data(), (int)reported.size(), &no_time); // empties the queue; poll knows better which are ready
    for (Waitable &other : others) {
        pollfd input{(int)other.handle, POLLIN, 0};
        other.ready = other.handle != kNoHandle && poll(&input, 1, 0) > 0;
    }
    return true;
}

bool MacWindow::next_event(Event &out) {
    if (events_.empty()) return false;
    out = std::move(events_.front());
    events_.pop_front();
    return true;
}

void MacWindow::size_changed() {
    const NSSize size = [view_ convertSizeToBacking:view_.bounds.size];
    width_ = std::max(1, (int)size.width);
    height_ = std::max(1, (int)size.height);
    if (events_.empty() || events_.back().kind != Event::Kind::Resize) push({.kind = Event::Kind::Resize});
    if (!in_wait_ || !window_.inLiveResize || !callbacks_.run_once) return;
    frame_pending_ = false; // AppKit keeps control until the button is released
    callbacks_.run_once();
}

// AppKit centers its buttons in a lower title bar than Marko's and has no setting for it, so the view that holds them gets the height of Marko's.
// It undoes this whenever it lays out the title bar: after a new size or title, and when leaving full screen.
void MacWindow::place_buttons() {
    if (title_bar_height_ <= 0 || (window_.styleMask & NSWindowStyleMaskFullScreen)) return;
    NSButton *close = [window_ standardWindowButton:NSWindowCloseButton], *minimize = [window_ standardWindowButton:NSWindowMiniaturizeButton], *zoom = [window_ standardWindowButton:NSWindowZoomButton];
    NSView *holder = close.superview.superview;
    if (!holder || !minimize || !zoom) return;
    const CGFloat distance = NSMinX(minimize.frame) - NSMinX(close.frame), margin = (title_bar_height_ - NSHeight(close.frame)) / 2; // the same above and at the left
    NSRect bar = holder.frame;
    bar.size.height = title_bar_height_;
    bar.origin.y = NSHeight(window_.frame) - title_bar_height_;
    holder.frame = bar;
    CGFloat left = margin;
    for (NSButton *button : {close, minimize, zoom}) {
        [button setFrameOrigin:NSMakePoint(left, margin)];
        left += distance;
    }
}

WindowSize MacWindow::size_to_restore() const {
    const bool is_maximized = maximized();
    const NSSize size = is_maximized ? floating_size_ : view_.frame.size;
    return {.width = (int)std::lround(size.width), .height = (int)std::lround(size.height), .maximized = is_maximized};
}

NSPoint MacWindow::position_of(NSEvent *event) const {
    const NSPoint at = [view_ convertPoint:event.locationInWindow fromView:nil];
    return NSMakePoint(at.x * scale(), at.y * scale());
}

void MacWindow::push_pointer(Event::Kind kind, NSEvent *event, uint32_t button) {
    if (kind == Event::Kind::PointerDown) last_press_ = event;
    const NSPoint at = position_of(event);
    Event pointer{.kind = kind, .x = (float)at.x, .y = (float)at.y, .button = button, .time_ms = (uint32_t)(int64_t)(event.timestamp * 1000), .mods = translated(kKeyNone, event.modifierFlags).mods};
    if (kind == Event::Kind::PointerMove && !events_.empty() && events_.back().kind == kind) events_.back() = std::move(pointer);
    else push(std::move(pointer));
}

void MacWindow::push_scroll(NSEvent *event) {
    const bool smooth = event.hasPreciseScrollingDeltas;
    const float unit = smooth ? 1 / kTouchpadSpeed : kWheelStep / kWheelStepsPerNotch; // a touchpad moves the page exactly with the fingers
    const NSPoint at = position_of(event);
    const auto scroll = [&](CGFloat distance, bool horizontal) {
        if (distance != 0) push({.kind = Event::Kind::Scroll, .x = (float)at.x, .y = (float)at.y, .delta = (float)-distance * unit, .smooth_device = smooth, .horizontal = horizontal, .mods = translated(kKeyNone, event.modifierFlags).mods});
    };
    scroll(event.scrollingDeltaY, false);
    scroll(event.scrollingDeltaX, true);
}

// ---- Drawing ----

void MacWindow::free_spare_buffer() {
    for (Buffer &buffer : buffers_) if (&buffer != showing_) release(buffer);
    has_spare_ = false;
}

// Two buffers take turns, because the window server reads the one that is shown.
bool MacWindow::begin_frame(Canvas &canvas) {
    const int w = (width_ + kSurfaceAlignment - 1) / kSurfaceAlignment * kSurfaceAlignment, h = height_;
    drawing_ = nullptr;
    for (Buffer &buffer : buffers_) if (!drawing_ && &buffer != showing_ && !(buffer.surface && IOSurfaceIsInUse(buffer.surface))) drawing_ = &buffer;
    if (!drawing_) {
        frame_pending_ = true; // try again soon
        frame_due_ms_ = now_ms() + 1;
        return false;
    }
    if (drawing_->w != w || drawing_->h != h) {
        release(*drawing_);
        NSDictionary *properties = @{(__bridge id)kIOSurfaceWidth: @(w), (__bridge id)kIOSurfaceHeight: @(h), (__bridge id)kIOSurfaceBytesPerElement: @4, (__bridge id)kIOSurfaceBytesPerRow: @(w * 4), (__bridge id)kIOSurfacePixelFormat: @((uint32_t)'BGRA')};
        *drawing_ = {IOSurfaceCreate((__bridge CFDictionaryRef)properties), w, h};
        if (!drawing_->surface) { *drawing_ = {}; return false; }
        CGColorSpaceRef colors = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        if (CFPropertyListRef description = CGColorSpaceCopyPropertyList(colors)) {
            IOSurfaceSetValue(drawing_->surface, kIOSurfaceColorSpace, description);
            CFRelease(description);
        }
        CGColorSpaceRelease(colors);
    }
    IOSurfaceLock(drawing_->surface, 0, nullptr);
    canvas = {.pixels = static_cast<uint32_t *>(IOSurfaceGetBaseAddress(drawing_->surface)), .width = w, .height = h};
    canvas.reset_clip();
    return true;
}

void MacWindow::end_frame() {
    IOSurfaceUnlock(drawing_->surface, 0, nullptr);
    [CATransaction begin];
    CATransaction.disableActions = YES;
    view_.layer.contentsRect = CGRectMake(0, 0, (CGFloat)width_ / drawing_->w, 1); // leaves out what was added for the alignment
    view_.layer.contents = (__bridge id)drawing_->surface;
    [CATransaction commit];
    [CATransaction flush];
    showing_ = drawing_;
    has_spare_ = std::ranges::any_of(buffers_, [&](const Buffer &buffer) { return &buffer != showing_ && buffer.surface; });
    spare_due_ms_ = now_ms() + kSpareBufferMs;
    const NSInteger rate = window_.screen.maximumFramesPerSecond;
    frame_pending_ = true;
    frame_due_ms_ = now_ms() + 1000 / (rate > 0 ? rate : kUsualRefreshRate);
    if (std::exchange(shown_, true)) return;
    [window_ makeKeyAndOrderFront:nil]; // only now, so it does not appear empty
    [NSApp activateIgnoringOtherApps:YES];
}

void MacWindow::activate(const std::string &) {
    if (!shown_) return; // `end_frame` will do it
    if (window_.miniaturized) [window_ deminiaturize:nil];
    [window_ makeKeyAndOrderFront:nil];
    [window_ orderFrontRegardless]; // newer systems may refuse the focus while another program is active
    [NSApp activateIgnoringOtherApps:YES];
}

// ---- Clipboard ----

void MacWindow::copy_text(std::string text) {
    if (text.empty()) return;
    [NSPasteboard.generalPasteboard clearContents];
    [NSPasteboard.generalPasteboard setString:text_of(text) forType:NSPasteboardTypeString];
}

void MacWindow::copy_files(const CopiedFiles &files) {
    NSMutableArray<NSURL *> *addresses = [NSMutableArray new];
    for (const std::string &path : files.paths) [addresses addObject:[NSURL fileURLWithPath:text_of(path)]];
    NSPasteboard *board = NSPasteboard.generalPasteboard;
    [board clearContents];
    [board writeObjects:addresses];
    if (files.cut) [board setString:@"1" forType:kCutType];
}

std::string MacWindow::clipboard_text() {
    NSString *text = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
    return text ? std::string(text.UTF8String) : std::string();
}

CopiedFiles MacWindow::clipboard_files() {
    CopiedFiles files;
    NSPasteboard *board = NSPasteboard.generalPasteboard;
    for (NSURL *address in [board readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}]) files.paths.emplace_back(address.fileSystemRepresentation);
    files.cut = [board stringForType:kCutType] != nil;
    return files;
}

} // namespace

std::unique_ptr<Window> make_window() { return std::make_unique<MacWindow>(); }
