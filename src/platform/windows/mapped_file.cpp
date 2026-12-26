// See mapped_file.h.
#include "../mapped_file.h"
#include "win.h"

MappedFile::MappedFile(const std::string &path) {
    const Handle file(CreateFileW(native_path(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr));
    LARGE_INTEGER size{};
    if (!file || !GetFileSizeEx(file.get(), &size) || size.QuadPart == 0) return;
    const Handle mapping(CreateFileMappingW(file.get(), nullptr, PAGE_READONLY, 0, 0, nullptr)); // the view keeps it alive
    if (!mapping) return;
    data_ = MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, 0);
    size_ = data_ ? (size_t)size.QuadPart : 0;
}

MappedFile::~MappedFile() { if (data_) UnmapViewOfFile(data_); }
