// Marko: a small Markdown, text and YAML reader and editor for Linux, Windows and macOS.
#include "app.h"
#include "clock.h"
#include "paths.h"
#include "platform/launch.h"
#include "platform/system.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace {

constexpr const char *kUsage =
    "usage:\n"
    "       marko             continue where you left off\n"
    "       marko FOLDER      show it in the sidebar\n"
    "       marko FILE        a file that does not exist yet is created when you type\n"
    "While Marko is running, FOLDER and FILE open in its window.\n"
    "       marko --foreground [FOLDER|FILE]   keep the terminal until the window is closed\n"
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

int run_window(Fonts &fonts, const OpenRequest &first, Instance &instance) {
    const std::unique_ptr<Window> window = make_window();
    App app(fonts, window.get());
    std::string error;
    if (!window->open("Marko", app.load_session(), error)) return fail(error);
    app.resize(window->width(), window->height(), window->scale());
    if (!app.start(first.path, error)) return fail(error);
    if (!first.activation_token.empty()) window->activate(first.activation_token);
    report_started();
    const auto handle_events = [&] { for (Event event; window->next_event(event);) app.handle(event); };
    window->set_callbacks({
        .run_once = [&] { handle_events(); app.tick(now_ms()); draw_if_needed(app, *window); },
        .quit = [&] {
            app.handle({.kind = Event::Kind::Close});
            if (app.should_quit()) app.finish();
            return app.should_quit();
        }});
    const auto handle_request = [&] {
        const std::optional<OpenRequest> request = instance.next_request();
        if (!request) return;
        if (!request->path.empty()) app.handle({.kind = Event::Kind::OpenFile, .path = request->path});
        window->activate(request->activation_token);
    };
    while (!app.should_quit()) {
        app.tick(now_ms());
        draw_if_needed(app, *window);
        const auto [file_watch, process, print_dialog] = app.waitables();
        std::array waitables{file_watch, process, print_dialog, Waitable{instance.handle()}};
        if (!window->wait(app.wait_ms(now_ms()), waitables)) { app.finish(); return 1; }
        handle_events(); // first, so typing counts as unsaved when the file changes
        app.on_ready(std::span(waitables).first<3>());
        if (waitables.back().ready) handle_request();
    }
    app.finish();
    return 0;
}

int snapshot(char **arguments) {
    const int width = atoi(arguments[1]), height = atoi(arguments[2]);
    if (width < 100 || height < 100 || width > 8000 || height > 8000) return fail("snapshot size must be 100 to 8000");
    Fonts fonts;
    std::string error;
    if (!fonts.load(error)) return fail(error);
    App app(fonts, nullptr);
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

// The fonts are loaded last: a call that only hands its file over does not need them.
int open_window(const std::string &path) {
    const OpenRequest request{.path = path.empty() ? "" : normal_path(path), .activation_token = take_activation_token()};
    Instance instance;
    if (instance.hand_over(request)) return 0;
    Fonts fonts;
    std::string error;
    if (!fonts.load(error)) return fail(error);
    return run_window(fonts, request, instance);
}

} // namespace

int main(int argc, char **argv) {
    if (const std::optional<int> done = start_platform(argc, argv)) return *done;
    const std::span<char *> arguments(argv + 1, argc > 0 ? (size_t)argc - 1 : 0);
    if (arguments.size() == 7 && std::string_view(arguments[0]) == "--snapshot") return snapshot(arguments.data() + 1);
    const bool foreground = !arguments.empty() && std::string_view(arguments[0]) == "--foreground";
    const auto paths = arguments.subspan(foreground ? 1 : 0);
    if (paths.size() > 1 || (paths.size() == 1 && paths[0][0] == '-')) { report_failure(kUsage); return 2; }
    if (!foreground) if (const std::optional<int> done = leave_terminal(argv)) return *done;
    return open_window(paths.empty() ? "" : paths[0]);
}
