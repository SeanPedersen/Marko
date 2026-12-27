// Windows headers and text conversion. marko uses UTF-8 and '/' everywhere else.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>
#include <string_view>
#include <system_error>
#include <utility>

inline constexpr const wchar_t *kWindowClass = L"marko";
inline constexpr ULONG_PTR kOpenRequest = 0x6E6F6F74; // marks the WM_COPYDATA message with a path in UTF-8 that a later call sends, see launch.cpp

std::wstring wide(std::string_view utf8);
std::string narrow(std::wstring_view utf16);
std::wstring native_path(std::string_view path);        // with backslashes, which the shell functions insist on
std::string portable_path(std::wstring_view path);      // the other way round
std::wstring environment_variable(const wchar_t *name); // empty if it is not set

inline std::error_code windows_error(DWORD code) { return {(int)code, std::system_category()}; }
inline std::error_code last_windows_error() { return windows_error(GetLastError()); }

class Handle { // closes it
public:
    Handle() = default;
    explicit Handle(HANDLE handle) : handle_(handle == INVALID_HANDLE_VALUE ? nullptr : handle) {}
    Handle(Handle &&other) noexcept : handle_(other.handle_) { other.handle_ = nullptr; }
    Handle &operator=(Handle &&other) noexcept { std::swap(handle_, other.handle_); return *this; }
    ~Handle() { if (handle_) CloseHandle(handle_); }
    HANDLE get() const { return handle_; }
    HANDLE release() { return std::exchange(handle_, nullptr); }
    explicit operator bool() const { return handle_ != nullptr; }

private:
    HANDLE handle_ = nullptr;
};
