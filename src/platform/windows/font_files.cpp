// See font_files.h.
#include "../font_files.h"
#include "win.h"

namespace {

std::vector<std::string> font_directories() {
    std::vector<std::string> directories{portable_path(environment_variable(L"SystemRoot")) + "/Fonts"};
    if (const std::wstring local = environment_variable(L"LOCALAPPDATA"); !local.empty()) directories.push_back(portable_path(local) + "/Microsoft/Windows/Fonts"); // installed for this user
    return directories;
}

} // namespace

const SystemFonts &system_fonts() {
    static const SystemFonts fonts{
        .directories = font_directories(),
        .sans = {{{"segoeui.ttf"}, {"arial.ttf"}, {"tahoma.ttf"}},
                 {{"segoeuib.ttf"}, {"arialbd.ttf"}, {"tahomabd.ttf"}},
                 {{"segoeuii.ttf"}, {"ariali.ttf"}},
                 {{"segoeuiz.ttf"}, {"arialbi.ttf"}}},
        .mono = {{{"consola.ttf"}, {"cour.ttf"}},
                 {{"consolab.ttf"}, {"courbd.ttf"}}},
        .serif = {{{"georgia.ttf"}, {"times.ttf"}},
                  {{"georgiab.ttf"}, {"timesbd.ttf"}},
                  {{"georgiai.ttf"}, {"timesi.ttf"}},
                  {{"georgiaz.ttf"}, {"timesbi.ttf"}}},
        .fallback = {{"msyh.ttc", 0}, {"YuGothR.ttc", 0}, {"malgun.ttf"}, {"seguisym.ttf"}, {"arial.ttf"}},
        .fallback_bold = {{"msyhbd.ttc", 0}, {"YuGothB.ttc", 0}, {"malgunbd.ttf"}},
        .emoji = {}, // Segoe UI Emoji has layers of outlines instead of pictures
        .advice = "Segoe UI and Arial are both missing"};
    return fonts;
}
