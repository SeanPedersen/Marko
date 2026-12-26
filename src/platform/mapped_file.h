// A file mapped read-only into memory: only the pages actually used occupy RAM.
#pragma once
#include <cstddef>
#include <string>
#include <utility>

class MappedFile {
public:
    MappedFile() = default;
    explicit MappedFile(const std::string &path); // empty if it cannot be read
    MappedFile(MappedFile &&other) noexcept : data_(std::exchange(other.data_, nullptr)), size_(std::exchange(other.size_, 0)) {}
    MappedFile &operator=(MappedFile &&other) noexcept { std::swap(data_, other.data_); std::swap(size_, other.size_); return *this; }
    ~MappedFile();

    const unsigned char *data() const { return static_cast<const unsigned char *>(data_); }
    size_t size() const { return size_; }

private:
    void *data_ = nullptr;
    size_t size_ = 0;
};
