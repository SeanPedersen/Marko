// Saving writes a temporary file next to the target and renames it, so a crash never leaves half a file.
#include "file_store.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>

#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

constexpr uintmax_t kMaxFileBytes = 64u << 20;
constexpr mode_t kNewFileMode = 0644;

bool write_all(int fd, std::string_view bytes) {
    while (!bytes.empty()) {
        const ssize_t n = write(fd, bytes.data(), bytes.size());
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        bytes.remove_prefix((size_t)n);
    }
    return true;
}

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
    const std::string target = ec ? path : resolved.string();
    const std::string bytes = encode_text(text, format);
    struct stat existing {};
    const bool replaces = stat(target.c_str(), &existing) == 0;
    std::string temporary = target + ".XXXXXX";
    const int fd = mkstemp(temporary.data());
    if (fd < 0) { error = std::string("cannot save: ") + strerror(errno); return false; }
    bool ok = write_all(fd, bytes) && fchmod(fd, replaces ? existing.st_mode & 07777 : kNewFileMode) == 0 && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    ok = ok && rename(temporary.c_str(), target.c_str()) == 0;
    if (!ok) {
        error = std::string("cannot save: ") + strerror(errno);
        unlink(temporary.c_str());
        return false;
    }
    hash = std::hash<std::string_view>{}(bytes);
    return true;
}
