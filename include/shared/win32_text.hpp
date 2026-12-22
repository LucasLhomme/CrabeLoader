/*
** CrabeLoader
** File description:
** Lightweight Win32 UTF-8/UTF-16 conversion helpers and RAII COM apartment guard.
** Header-only with zero loader or domain dependencies for use in installer and DLLs.
** Replaces duplicated MultiByteToWideChar, WideCharToMultiByte, and CoInitialize wrappers.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_SHARED_WIN32_TEXT_HPP_
#define CRABELOADER_SHARED_WIN32_TEXT_HPP_

#include <windows.h>
#include <objbase.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace crabe::shared {

// Converts a UTF-8 string view into a UTF-16 std::wstring.
[[nodiscard]] inline std::wstring utf8ToWide(std::string_view utf8Text)
{
    if (utf8Text.empty())
        return {};
    const int requiredChars = MultiByteToWideChar(
        CP_UTF8, 0, utf8Text.data(), static_cast<int>(utf8Text.size()), nullptr, 0);
    if (requiredChars <= 0)
        return {};
    std::wstring wideText(static_cast<std::size_t>(requiredChars), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8Text.data(), static_cast<int>(utf8Text.size()), wideText.data(), requiredChars);
    return wideText;
}

// Converts a UTF-16 string view into a UTF-8 std::string.
[[nodiscard]] inline std::string wideToUtf8(std::wstring_view wideText)
{
    if (wideText.empty())
        return {};
    const int requiredBytes = WideCharToMultiByte(
        CP_UTF8, 0, wideText.data(), static_cast<int>(wideText.size()), nullptr, 0, nullptr, nullptr);
    if (requiredBytes <= 0)
        return {};
    std::string utf8Text(static_cast<std::size_t>(requiredBytes), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wideText.data(), static_cast<int>(wideText.size()), utf8Text.data(), requiredBytes,
        nullptr, nullptr);
    return utf8Text;
}

// RAII scope guard for initializing and releasing a COM apartment on the current thread.
class ComApartment final {
public:
    explicit ComApartment(DWORD concurrencyModel = COINIT_MULTITHREADED) noexcept
        : _initialized(SUCCEEDED(CoInitializeEx(nullptr, concurrencyModel)))
    {
    }

    ~ComApartment()
    {
        if (_initialized)
            CoUninitialize();
    }

    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;
    ComApartment(ComApartment&&) = delete;
    ComApartment& operator=(ComApartment&&) = delete;

    [[nodiscard]] bool isInitialized() const noexcept { return _initialized; }

private:
    bool _initialized{false};
};

} // namespace crabe::shared

#endif // CRABELOADER_SHARED_WIN32_TEXT_HPP_
