// See font_files.h.
#include "../font_files.h"

#include <cstdlib>

namespace {

constexpr int kNotoCjkSimplifiedChinese = 2;

std::vector<std::string> font_directories() {
    std::vector<std::string> directories{"/usr/share/fonts", "/usr/local/share/fonts"};
    if (const char *home = getenv("HOME")) directories.push_back(std::string(home) + "/.local/share/fonts");
    return directories;
}

} // namespace

const SystemFonts &system_fonts() {
    static const SystemFonts fonts{
        .directories = font_directories(),
        .sans = {{{"NotoSans-Regular.ttf"}, {"DejaVuSans.ttf"}, {"LiberationSans-Regular.ttf"}, {"Ubuntu-R.ttf"}, {"Cantarell-Regular.otf"}},
                 {{"NotoSans-Bold.ttf"}, {"DejaVuSans-Bold.ttf"}, {"LiberationSans-Bold.ttf"}, {"Ubuntu-B.ttf"}},
                 {{"NotoSans-Italic.ttf"}, {"DejaVuSans-Oblique.ttf"}, {"LiberationSans-Italic.ttf"}, {"Ubuntu-RI.ttf"}},
                 {{"NotoSans-BoldItalic.ttf"}, {"DejaVuSans-BoldOblique.ttf"}, {"LiberationSans-BoldItalic.ttf"}, {"Ubuntu-BI.ttf"}}},
        .mono = {{{"NotoSansMono-Regular.ttf"}, {"DejaVuSansMono.ttf"}, {"LiberationMono-Regular.ttf"}, {"UbuntuMono-R.ttf"}},
                 {{"NotoSansMono-Bold.ttf"}, {"DejaVuSansMono-Bold.ttf"}, {"LiberationMono-Bold.ttf"}, {"UbuntuMono-B.ttf"}}},
        .serif = {{{"NotoSerif-Regular.ttf"}, {"DejaVuSerif.ttf"}, {"LiberationSerif-Regular.ttf"}},
                  {{"NotoSerif-Bold.ttf"}, {"DejaVuSerif-Bold.ttf"}, {"LiberationSerif-Bold.ttf"}},
                  {{"NotoSerif-Italic.ttf"}, {"DejaVuSerif-Italic.ttf"}, {"LiberationSerif-Italic.ttf"}},
                  {{"NotoSerif-BoldItalic.ttf"}, {"DejaVuSerif-BoldItalic.ttf"}, {"LiberationSerif-BoldItalic.ttf"}}},
        .fallback = {{"NotoSansCJK-Regular.ttc", kNotoCjkSimplifiedChinese}, {"NotoSansSymbols-Regular.ttf"}, {"NotoSansSymbols2-Regular.ttf"}, {"NotoSansMath-Regular.ttf"}, {"DejaVuSans.ttf"}},
        .fallback_bold = {{"NotoSansCJK-Bold.ttc", kNotoCjkSimplifiedChinese}},
        .emoji = {{"NotoColorEmoji.ttf"}},
        .advice = "install noto-fonts or ttf-dejavu"};
    return fonts;
}
