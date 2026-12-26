// See file_store.h.
#include "file_store.h"
#include "platform/files.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>

namespace fs = std::filesystem;

namespace {

constexpr uintmax_t kMaxFileBytes = 64u << 20;

} // namespace

bool file_exists(const std::string &path) {
    std::error_code ec;
    return fs::exists(path, ec);
}

bool read_text_file(const std::string &path, TextFile &out, std::string &error) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) { error = "not a readable file: " + path; return false; }
    const uintmax_t size = fs::file_size(path, ec);
    if (ec || size > kMaxFileBytes) { error = "file is larger than 64 MiB: " + path; return false; }
    const std::unique_ptr<FILE, int (*)(FILE *)> file(fopen(path.c_str(), "rb"), fclose);
    if (!file) { error = path + ": " + strerror(errno); return false; }
    std::string bytes(size, '\0');
    bytes.resize(fread(bytes.data(), 1, size, file.get()));
    out.hash = std::hash<std::string_view>{}(bytes);
    out.text = decode_text(std::move(bytes), out.format);
    return true;
}

bool write_text_file(const std::string &path, std::string_view text, const TextFormat &format, size_t &hash, std::string &error) {
    std::error_code ec;
    const fs::path resolved = fs::weakly_canonical(path, ec); // keep symbolic links intact
    const std::string target = ec ? path : resolved.generic_string();
    const std::string bytes = encode_text(text, format);
    if (const std::error_code failure = replace_file(target, bytes)) { error = "cannot save: " + failure.message(); return false; }
    hash = std::hash<std::string_view>{}(bytes);
    return true;
}
