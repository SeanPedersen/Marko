// marko: a small Markdown, text and YAML reader and editor for Linux, Windows and macOS.
#include "app.h"
#include "clock.h"
#include "platform/system.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>

namespace {

constexpr int kInitialWidth = 1280, kInitialHeight = 760;
constexpr const char *kUsage =
    "usage:\n"
    "       marko             continue where you left off\n"
    "       marko FOLDER      show it in the sidebar\n"
    "       marko FILE        a file that does not exist yet is created when you type\n"
    "       marko --snapshot OUT.ppm WIDTH HEIGHT THEME SCROLL FILE   draw one frame without a window\n";

int fail(const std::string &message) {
    report_failure(message);
    return 1;
}

void draw_if_needed(App &app, Window &window) {
    Canvas canvas;
    if (!window.can_draw() || !app.dirty() || !window.begin_frame(canvas)) return;
    app.draw(canvas);
    window.end_frame();
}

int run_window(Fonts &fonts, const std::string &path) {
    const std::unique_ptr<Window> window = make_window();
    App app(fonts, window.get());
    std::string error;
    if (!window->open("marko", kInitialWidth, kInitialHeight, error)) return fail(error);
    app.resize(window->width(), window->height(), window->scale());
    if (!app.start(path, error)) return fail(error);
    const auto handle_events = [&] { for (Event event; window->next_event(event);) app.handle(event); };
    window->set_callbacks({
        .run_once = [&] { handle_events(); app.tick(now_ms()); draw_if_needed(app, *window); },
        .quit = [&] {
            app.handle({.kind = Event::Kind::Close});
            if (app.should_quit()) app.finish();
            return app.should_quit();
        }});
    while (!app.should_quit()) {
        app.tick(now_ms());
        draw_if_needed(app, *window);
        auto waitables = app.waitables();
        if (!window->wait(app.wait_ms(now_ms()), waitables)) { app.finish(); return 1; }
        handle_events(); // first, so typing counts as unsaved when the file changes
        app.on_ready(waitables);
    }
    app.finish();
    return 0;
}

int snapshot(Fonts &fonts, char **arguments) {
    const int width = atoi(arguments[1]), height = atoi(arguments[2]);
    if (width < 100 || height < 100 || width > 8000 || height > 8000) return fail("snapshot size must be 100 to 8000");
    App app(fonts, nullptr);
    std::string error;
    app.resize(width, height, 1);
    if (!app.start(arguments[5], error)) return fail(error);
    app.set_theme((size_t)atoi(arguments[3]));
    app.handle({.kind = Event::Kind::Scroll, .x = (float)width / 2, .y = (float)height / 2, .delta = (float)atof(arguments[4]) / kTouchpadSpeed, .smooth_device = true});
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
    if (const std::optional<int> done = start_platform(argc, argv)) return *done;
    const bool is_snapshot = argc == 8 && strcmp(argv[1], "--snapshot") == 0;
    if (!is_snapshot && (argc > 2 || (argc == 2 && argv[1][0] == '-'))) { report_failure(kUsage); return 2; }
    Fonts fonts;
    std::string error;
    if (!fonts.load(error)) return fail(error);
    return is_snapshot ? snapshot(fonts, argv + 2) : run_window(fonts, argc == 2 ? argv[1] : "");
}
