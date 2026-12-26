// See mapped_file.h.
#include "../mapped_file.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

MappedFile::MappedFile(const std::string &path) {
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    struct stat info {};
    void *mapped = fstat(fd, &info) == 0 && info.st_size > 0 ? mmap(nullptr, (size_t)info.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    if (mapped == MAP_FAILED) return;
    data_ = mapped;
    size_ = (size_t)info.st_size;
    madvise(data_, size_, MADV_RANDOM); // no read-ahead: glyph lookups are scattered
}

MappedFile::~MappedFile() { if (data_) munmap(data_, size_); }
