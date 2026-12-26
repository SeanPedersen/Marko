// See win.h.
#include "win.h"

#include <algorithm>
#include <utility>

std::wstring wide(std::string_view utf8) {
    std::wstring out((size_t)MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), out.data(), (int)out.size());
    return out;
}

std::string narrow(std::wstring_view utf16) {
    std::string out((size_t)WideCharToMultiByte(CP_UTF8, 0, utf16.data(), (int)utf16.size(), nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, utf16.data(), (int)utf16.size(), out.data(), (int)out.size(), nullptr, nullptr);
    return out;
}

std::wstring native_path(std::string_view path) {
    std::wstring out = wide(path);
    std::ranges::replace(out, L'/', L'\\');
    return out;
}

std::string portable_path(std::wstring_view path) {
    std::string out = narrow(path);
    std::ranges::replace(out, '\\', '/');
    return out;
}

std::wstring environment_variable(const wchar_t *name) {
    std::wstring value(GetEnvironmentVariableW(name, nullptr, 0), L'\0');
    if (!value.empty()) value.resize(GetEnvironmentVariableW(name, value.data(), (DWORD)value.size()));
    return value;
}
