// Which of the fonts that come with the system are used.
#pragma once
#include <string>
#include <vector>

inline constexpr int kMatchStyle = -1;

struct FontFile {
    const char *name;
    int index = kMatchStyle; // in a collection (.ttc); kMatchStyle: the regular, bold or italic one, as needed
};
using FontFiles = std::vector<FontFile>; // the first that exists is used

struct SystemFonts {
    std::vector<std::string> directories;
    FontFiles sans[4], mono[2], serif[4]; // regular, bold, italic, bold italic
    FontFiles fallback, fallback_bold;    // for characters missing above; all that exist are used
    FontFiles emoji;                      // the first that exists is used, if it consists of pictures
    const char *advice;                   // when there is no font at all
};

const SystemFonts &system_fonts();
