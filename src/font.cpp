// Font files are memory-mapped, so only the pages actually used occupy RAM.
#include "font.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <span>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb/stb_truetype.h"

namespace fs = std::filesystem;

struct Fonts::File {
    void *data = nullptr;
    size_t size = 0;
    stbtt_fontinfo info{};
    float unit_scale = 0; // pixels per font unit at size 1
    float ascent = 0, descent = 0;

    File() = default;
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    ~File() { if (data) munmap(data, size); }

    static std::unique_ptr<File> open(const std::string &path, int collection_index) {
        const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        struct stat st {};
        if (fd < 0 || fstat(fd, &st) != 0 || st.st_size == 0) { if (fd >= 0) close(fd); return nullptr; }
        auto file = std::make_unique<File>();
        void *mapped = mmap(nullptr, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        close(fd);
        if (mapped == MAP_FAILED) return nullptr;
        file->data = mapped;
        file->size = (size_t)st.st_size;
        madvise(mapped, file->size, MADV_RANDOM); // no read-ahead: glyph lookups are scattered
        const auto *bytes = static_cast<const unsigned char *>(mapped);
        int offset = stbtt_GetFontOffsetForIndex(bytes, collection_index);
        if (offset < 0) offset = stbtt_GetFontOffsetForIndex(bytes, 0);
        if (offset < 0 || !stbtt_InitFont(&file->info, bytes, offset)) return nullptr;
        int ascent = 0, descent = 0, gap = 0;
        stbtt_GetFontVMetrics(&file->info, &ascent, &descent, &gap);
        file->unit_scale = stbtt_ScaleForMappingEmToPixels(&file->info, 1.0f);
        file->ascent = ascent * file->unit_scale;
        file->descent = -descent * file->unit_scale;
        return file;
    }
};

namespace {

constexpr int16_t kKernUnknown = std::numeric_limits<int16_t>::min();
constexpr int kSubpixelSteps = 4;
constexpr float kSizeSteps = 8.0f;
constexpr size_t kGlyphBlockBytes = 64 * 1024, kMaxGlyphBlocks = 16;
constexpr int kNotoCjkSimplifiedChinese = 2; // index inside NotoSansCJK-*.ttc

using Candidates = std::vector<const char *>;

const Candidates kFaceFiles[] = {
    {"NotoSans-Regular.ttf", "DejaVuSans.ttf", "LiberationSans-Regular.ttf", "Ubuntu-R.ttf", "Cantarell-Regular.otf"},
    {"NotoSans-Bold.ttf", "DejaVuSans-Bold.ttf", "LiberationSans-Bold.ttf", "Ubuntu-B.ttf"},
    {"NotoSans-Italic.ttf", "DejaVuSans-Oblique.ttf", "LiberationSans-Italic.ttf", "Ubuntu-RI.ttf"},
    {"NotoSans-BoldItalic.ttf", "DejaVuSans-BoldOblique.ttf", "LiberationSans-BoldItalic.ttf", "Ubuntu-BI.ttf"},
    {"NotoSansMono-Regular.ttf", "DejaVuSansMono.ttf", "LiberationMono-Regular.ttf", "UbuntuMono-R.ttf"},
    {"NotoSansMono-Bold.ttf", "DejaVuSansMono-Bold.ttf", "LiberationMono-Bold.ttf", "UbuntuMono-B.ttf"},
    {"NotoSerif-Regular.ttf", "DejaVuSerif.ttf", "LiberationSerif-Regular.ttf"},
    {"NotoSerif-Bold.ttf", "DejaVuSerif-Bold.ttf", "LiberationSerif-Bold.ttf"},
    {"NotoSerif-Italic.ttf", "DejaVuSerif-Italic.ttf", "LiberationSerif-Italic.ttf"},
    {"NotoSerif-BoldItalic.ttf", "DejaVuSerif-BoldItalic.ttf", "LiberationSerif-BoldItalic.ttf"},
};
const Candidates kFallbackFiles = {"NotoSansCJK-Regular.ttc", "NotoSansSymbols-Regular.ttf", "NotoSansSymbols2-Regular.ttf", "NotoSansMath-Regular.ttf", "DejaVuSans.ttf"};
const Candidates kFallbackBoldFiles = {"NotoSansCJK-Bold.ttc"};

using FontIndex = std::unordered_map<std::string, std::string>; // file name -> path

FontIndex index_font_files() {
    FontIndex index;
    std::vector<std::string> roots{"/usr/share/fonts", "/usr/local/share/fonts"};
    if (const char *home = getenv("HOME")) roots.push_back(std::string(home) + "/.local/share/fonts");
    auto wanted = [](const std::string &name) {
        auto listed = [&](const Candidates &c) { return std::ranges::any_of(c, [&](const char *n) { return name == n; }); };
        return std::ranges::any_of(kFaceFiles, listed) || listed(kFallbackFiles) || listed(kFallbackBoldFiles);
    };
    for (const auto &root : roots) {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = it->path().filename().string();
            if (wanted(name)) index.try_emplace(name, it->path().string());
        }
    }
    return index;
}

bool is_bold(Face f) { return f == Face::Bold || f == Face::BoldItalic || f == Face::MonoBold || f == Face::SerifBold || f == Face::SerifBoldItalic; }
bool is_mono(Face f) { return f == Face::Mono || f == Face::MonoBold; }

} // namespace

Fonts::Fonts() = default;
Fonts::~Fonts() = default;

int Fonts::open_file(const char *name) {
    const auto path = index_.find(name);
    if (path == index_.end()) return -1;
    if (const auto it = opened_.find(name); it != opened_.end()) return it->second;
    auto file = File::open(path->second, kNotoCjkSimplifiedChinese);
    if (!file) return -1;
    files_.push_back(std::move(file));
    return opened_[name] = (uint8_t)(files_.size() - 1);
}

bool Fonts::load_face(size_t face) {
    int found = -1;
    for (const char *name : kFaceFiles[face]) if ((found = open_file(name)) >= 0) break;
    primary_[face] = found >= 0 ? (uint8_t)found : primary_[0];
    return found >= 0;
}

bool Fonts::load(std::string &error) {
    index_ = index_font_files();
    for (size_t face = 0; face < (size_t)Face::Serif; face++) {
        if (load_face(face) || face > 0) continue;
        error = "no usable font found; install noto-fonts or ttf-dejavu";
        return false;
    }
    for (const char *name : kFallbackBoldFiles) if (const int f = open_file(name); f >= 0) fallback_bold_.push_back((uint8_t)f);
    for (const char *name : kFallbackFiles) if (const int f = open_file(name); f >= 0) fallback_.push_back((uint8_t)f);
    for (size_t face = 0; face < (size_t)Face::Serif; face++)
        for (char32_t cp = 0; cp < kAscii; cp++) ascii_[face][cp] = find((Face)face, cp);
    return true;
}

void Fonts::load_serif() {
    if (std::exchange(serif_loaded_, true)) return;
    for (size_t face = (size_t)Face::Serif; face < kFaces; face++) {
        load_face(face);
        for (char32_t cp = 0; cp < kAscii; cp++) ascii_[face][cp] = find((Face)face, cp);
    }
}

Fonts::Resolved Fonts::find(Face face, char32_t cp) const {
    auto in_file = [&](uint8_t f) -> Resolved {
        const int glyph = stbtt_FindGlyphIndex(&files_[f]->info, (int)cp);
        int advance = 0, bearing = 0;
        stbtt_GetGlyphHMetrics(&files_[f]->info, glyph, &advance, &bearing);
        return {f, (uint16_t)glyph, (uint16_t)std::max(advance, 0)};
    };
    const Resolved own = in_file(primary_[(size_t)face]);
    if (own.glyph || cp < ' ') return own;
    if (is_bold(face)) for (const uint8_t f : fallback_bold_) if (const Resolved r = in_file(f); r.glyph) return r;
    for (const uint8_t f : fallback_) if (const Resolved r = in_file(f); r.glyph) return r;
    return own;
}

Fonts::Resolved Fonts::resolve(Face face, char32_t cp) {
    if (cp < kAscii) return ascii_[(size_t)face][cp];
    const uint32_t key = (uint32_t)face << 24 | (uint32_t)cp;
    if (const auto it = resolved_.find(key); it != resolved_.end()) return it->second;
    return resolved_[key] = find(face, cp);
}

int Fonts::kerning(Face face, char32_t left, char32_t right) {
    auto &table = kerning_[(size_t)face];
    if (table.empty()) table.assign(kAscii * kAscii, kKernUnknown);
    int16_t &value = table[left * kAscii + right];
    if (value == kKernUnknown) {
        const Resolved l = resolve(face, left), r = resolve(face, right);
        value = l.file == r.file ? (int16_t)stbtt_GetGlyphKernAdvance(&files_[l.file]->info, l.glyph, r.glyph) : 0;
    }
    return value;
}

float Fonts::advance(Face face, float size, char32_t cp, char32_t previous) {
    const Resolved r = resolve(face, cp);
    int units = r.advance;
    if (previous > ' ' && previous < kAscii && cp > ' ' && cp < kAscii && !is_mono(face)) units += kerning(face, previous, cp);
    return units * files_[r.file]->unit_scale * size;
}

float Fonts::baseline(Face face, float size, float line_height) const {
    const File &f = *files_[primary_[(size_t)face]];
    return (line_height - (f.ascent + f.descent) * size) / 2 + f.ascent * size;
}

uint8_t *Fonts::allocate_mask(size_t bytes) {
    if (bytes > kGlyphBlockBytes) {
        glyph_blocks_.insert(glyph_blocks_.begin(), std::make_unique_for_overwrite<uint8_t[]>(bytes));
        return glyph_blocks_.front().get();
    }
    if (glyph_blocks_.empty() || glyph_block_used_ + bytes > kGlyphBlockBytes) {
        glyph_blocks_.push_back(std::make_unique_for_overwrite<uint8_t[]>(kGlyphBlockBytes));
        glyph_block_used_ = 0;
    }
    uint8_t *data = glyph_blocks_.back().get() + glyph_block_used_;
    glyph_block_used_ += bytes;
    return data;
}

const Glyph &Fonts::glyph(Face face, float size, char32_t cp, float x_fraction) {
    const Resolved r = resolve(face, cp);
    const auto size_key = (uint64_t)std::lround(size * kSizeSteps);
    const auto step = (uint64_t)std::clamp((int)(x_fraction * kSubpixelSteps), 0, kSubpixelSteps - 1);
    const uint64_t key = (uint64_t)r.file << 40 | (uint64_t)r.glyph << 24 | size_key << 4 | step;
    if (const auto it = glyphs_.find(key); it != glyphs_.end()) return it->second;

    if (glyph_blocks_.size() > kMaxGlyphBlocks) { // bounded: start over instead of tracking age
        glyphs_.clear();
        glyph_blocks_.clear();
        glyph_block_used_ = 0;
    }
    const File &file = *files_[r.file];
    const float scale = file.unit_scale * size_key / kSizeSteps, shift = (float)step / kSubpixelSteps;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphBitmapBoxSubpixel(&file.info, r.glyph, scale, scale, shift, 0, &x0, &y0, &x1, &y1);
    Glyph g{.offset_x = x0, .offset_y = y0};
    if (x1 > x0 && y1 > y0) {
        const int w = x1 - x0, h = y1 - y0;
        uint8_t *data = allocate_mask((size_t)w * h);
        stbtt_MakeGlyphBitmapSubpixel(&file.info, data, w, h, w, scale, scale, shift, 0, r.glyph);
        g.mask = {data, w, h};
    }
    return glyphs_[key] = g;
}

uint32_t Fonts::glyph_id(Face face, char32_t cp) {
    const Resolved r = resolve(face, cp);
    return (uint32_t)r.file << 16 | r.glyph;
}

const GlyphOutline &Fonts::outline(uint32_t glyph_id) {
    const auto [entry, is_new] = outlines_.try_emplace(glyph_id);
    GlyphOutline &out = entry->second;
    if (!is_new) return out;
    const File &file = *files_[glyph_id >> 16];
    const int glyph = (int)(glyph_id & 0xFFFF);
    const float scale = file.unit_scale;
    int advance = 0, bearing = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphHMetrics(&file.info, glyph, &advance, &bearing);
    stbtt_GetGlyphBox(&file.info, glyph, &x0, &y0, &x1, &y1);
    out = {.advance = (float)advance * scale, .x0 = (float)x0 * scale, .y0 = (float)y0 * scale, .x1 = (float)x1 * scale, .y1 = (float)y1 * scale};
    stbtt_vertex *vertices = nullptr;
    const int count = stbtt_GetGlyphShape(&file.info, glyph, &vertices);
    float x = 0, y = 0;
    for (const stbtt_vertex &v : std::span(vertices, (size_t)std::max(count, 0))) {
        GlyphOutline::Step step{.x = (float)v.x * scale, .y = (float)v.y * scale};
        const float cx = (float)v.cx * scale, cy = (float)v.cy * scale;
        if (v.type != STBTT_vmove) step.kind = v.type == STBTT_vline ? GlyphOutline::Step::Line : GlyphOutline::Step::Curve;
        if (v.type == STBTT_vcurve) { // a quadratic curve as a cubic one
            step.ax = x + (cx - x) * 2 / 3;
            step.ay = y + (cy - y) * 2 / 3;
            step.bx = step.x + (cx - step.x) * 2 / 3;
            step.by = step.y + (cy - step.y) * 2 / 3;
        } else if (v.type == STBTT_vcubic) {
            step.ax = cx;
            step.ay = cy;
            step.bx = (float)v.cx1 * scale;
            step.by = (float)v.cy1 * scale;
        }
        out.steps.push_back(step);
        x = step.x;
        y = step.y;
    }
    stbtt_FreeShape(&file.info, vertices);
    return out;
}
