/*
** CrabeLoader
** File description:
** Pure C++23 text, path, hashing, and little-endian integer utility helpers.
** Keeps zero Win32, logging, or domain dependencies so every layer may include it.
** Provides readable, bounds-safe building blocks shared across CLI, domain, and loader.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_SHARED_TEXT_UTILS_HPP_
#define CRABELOADER_SHARED_TEXT_UTILS_HPP_

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <span>
#include <string>
#include <string_view>

namespace crabe::shared {

inline constexpr std::uint32_t kFnv1a32OffsetBasis = 2166136261u;
inline constexpr std::uint32_t kFnv1a32Prime = 16777619u;

// Lowercases ASCII letters without depending on the active C locale.
[[nodiscard]] inline std::string lowercaseAscii(std::string_view inputText)
{
    std::string lowercased(inputText);
    std::ranges::transform(lowercased, lowercased.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return lowercased;
}

// Converts a filesystem path to UTF-8 text without throwing on unusual filenames.
[[nodiscard]] inline std::string pathToUtf8(const std::filesystem::path& filePath)
{
    const std::u8string utf8Text = filePath.u8string();
    return std::string(utf8Text.begin(), utf8Text.end());
}

// Formats a diagnostic location prefix ("path", "path:line:col", or "<no file>").
[[nodiscard]] inline std::string formatDiagnosticLocation(const std::filesystem::path& filePath,
                                                          std::size_t lineNumber,
                                                          std::size_t columnNumber,
                                                          std::string_view message)
{
    std::string formatted = filePath.empty() ? std::string("<no file>") : filePath.string();
    if (lineNumber != 0)
        formatted += std::format(":{}:{}", lineNumber, columnNumber);
    formatted += ": ";
    formatted += message;
    return formatted;
}

// Computes an FNV-1a 32-bit digest over a raw byte span.
[[nodiscard]] constexpr std::uint32_t fnv1a32(std::span<const std::uint8_t> bytes) noexcept
{
    std::uint32_t hash = kFnv1a32OffsetBasis;
    for (const std::uint8_t byte : bytes) {
        hash ^= byte;
        hash *= kFnv1a32Prime;
    }
    return hash;
}

// Computes an FNV-1a 32-bit digest over a character string view.
[[nodiscard]] constexpr std::uint32_t fnv1a32(std::string_view text) noexcept
{
    std::uint32_t hash = kFnv1a32OffsetBasis;
    for (const char character : text) {
        hash ^= static_cast<std::uint8_t>(character);
        hash *= kFnv1a32Prime;
    }
    return hash;
}

// Reads a little-endian 16-bit unsigned integer at the given offset.
[[nodiscard]] constexpr std::uint16_t readU16LE(std::span<const std::uint8_t> bytes,
                                                std::size_t offset) noexcept
{
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(bytes[offset]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8));
}

// Reads a little-endian 16-bit unsigned integer from a std::byte span.
[[nodiscard]] constexpr std::uint16_t readU16LE(std::span<const std::byte> bytes,
                                                std::size_t offset) noexcept
{
    return static_cast<std::uint16_t>(
        std::to_integer<unsigned>(bytes[offset]) |
        (std::to_integer<unsigned>(bytes[offset + 1]) << 8));
}

// Reads a little-endian 32-bit unsigned integer at the given offset.
[[nodiscard]] constexpr std::uint32_t readU32LE(std::span<const std::uint8_t> bytes,
                                                std::size_t offset) noexcept
{
    return static_cast<std::uint32_t>(readU16LE(bytes, offset)) |
           (static_cast<std::uint32_t>(readU16LE(bytes, offset + 2)) << 16);
}

// Reads a little-endian 32-bit unsigned integer from a std::byte span.
[[nodiscard]] constexpr std::uint32_t readU32LE(std::span<const std::byte> bytes,
                                                std::size_t offset) noexcept
{
    return static_cast<std::uint32_t>(readU16LE(bytes, offset)) |
           (static_cast<std::uint32_t>(readU16LE(bytes, offset + 2)) << 16);
}

// Reads a little-endian 32-bit unsigned integer from a 4-byte pointer.
[[nodiscard]] inline std::uint32_t readU32LE(const std::uint8_t* source) noexcept
{
    std::uint32_t value = 0;
    std::memcpy(&value, source, sizeof(value));
    return value;
}

// Writes a little-endian 32-bit unsigned integer to a 4-byte pointer.
inline void writeU32LE(std::uint8_t* destination, std::uint32_t value) noexcept
{
    std::memcpy(destination, &value, sizeof(value));
}

} // namespace crabe::shared

#endif // CRABELOADER_SHARED_TEXT_UTILS_HPP_
