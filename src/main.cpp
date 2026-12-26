// marko: a small Markdown, text and YAML reader and editor for Wayland.
#include "app.h"
#include "file_watch.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>

namespace {

constexpr int kInitialWidth = 1040, kInitialHeight = 760;
constexpr const char *kUsage =
    "usage: marko FILE        a file that does not exist yet is created when you save\n"
    "       marko --snapshot OUT.ppm WIDTH HEIGHT THEME SCROLL FILE   draw one frame without a window\n";

int64_t now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000ll + ts.tv_nsec / 1000000;
}

int fail(const std::string &message) {
    fprintf(stderr, "marko: %s\n", message.c_str());
    return 1;
}

int run_window(Fonts &fonts, const std::string &path) {
    Window window;
    App app(fonts, &window);
    FileWatch watch;
    std::string error, watched;
    if (!window.open("marko", kInitialWidth, kInitialHeight, error) || !app.open(path, error)) return fail(error);
    app.resize(window.width(), window.height(), window.scale());
    while (!app.should_quit()) {
        if (watched != app.path()) watch.watch(watched = app.path());
        app.tick(now_ms());
        if (window.can_draw()) {
            Canvas canvas;
            if (app.dirty() && window.begin_frame(canvas)) { app.draw(canvas); window.end_frame(); }
        }
        bool file_event = false;
        if (!window.wait(app.wait_ms(now_ms()), watch.fd(), file_event)) return 1;
        for (Event event; window.next_event(event);) app.handle(event); // first, so typing counts as unsaved when the file changes
        if (file_event && watch.changed()) app.file_changed();
    }
    return 0;
}

int snapshot(Fonts &fonts, char **arguments) {
    const int width = atoi(arguments[1]), height = atoi(arguments[2]);
    if (width < 100 || height < 100 || width > 8000 || height > 8000) return fail("snapshot size must be 100 to 8000");
    App app(fonts, nullptr);
    std::string error;
    app.resize(width, height, 1);
    if (!app.open(arguments[5], error)) return fail(error);
    app.set_theme((size_t)atoi(arguments[3]));
    app.handle({.kind = Event::Kind::Scroll, .x = (float)width - 1, .delta = (float)atof(arguments[4]), .smooth_device = true});
    std::vector<uint32_t> pixels((size_t)width * height);
    Canvas canvas{.pixels = pixels.data(), .width = width, .height = height};
    app.draw(canvas);
    const std::unique_ptr<FILE, int (*)(FILE *)> out(fopen(arguments[0], "wb"), fclose);
    if (!out) return fail("cannot write the snapshot");
    fprintf(out.get(), "P6\n%d %d\n255\n", width, height);
    for (const uint32_t p : pixels) for (const int shift : {16, 8, 0}) fputc((int)(p >> shift & 255), out.get());
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    const bool is_snapshot = argc == 8 && strcmp(argv[1], "--snapshot") == 0;
    if (!is_snapshot && (argc != 2 || argv[1][0] == '-')) { fputs(kUsage, stderr); return 2; }
    Fonts fonts;
    std::string error;
    if (!fonts.load(error)) return fail(error);
    return is_snapshot ? snapshot(fonts, argv + 2) : run_window(fonts, argv[1]);
}
