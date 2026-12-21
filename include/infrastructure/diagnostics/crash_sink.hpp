/*
** CrabeLoader
** File description:
** Declares the heap-free buffered Win32 crash report sink and timestamp/path helpers.
** Allocates nothing dynamically so report writing remains safe inside exception filters.
** Keeps Win32 handles encapsulated inside FileSink; formats no stack frames or symbols.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_INFRASTRUCTURE_DIAGNOSTICS_CRASH_SINK_HPP_
#define CRABELOADER_INFRASTRUCTURE_DIAGNOSTICS_CRASH_SINK_HPP_

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <windows.h>

namespace crabe::infrastructure::crash {

inline constexpr std::size_t kSinkCapacity = 8192;

// Copies source into destination, truncating to capacity and guaranteeing NUL termination.
void copyLabel(char* destination, std::size_t capacity, std::string_view source) noexcept;

// Buffered Win32 file writer performing zero heap allocations.
class FileSink final {
public:
    FileSink() = default;
    ~FileSink() = default;

    FileSink(const FileSink&) = delete;
    FileSink& operator=(const FileSink&) = delete;
    FileSink(FileSink&&) = delete;
    FileSink& operator=(FileSink&&) = delete;

    // Opens a report file at path, truncating any existing contents.
    [[nodiscard]] bool open(const char* path) noexcept;

    // Writes a single character, flushing when the internal buffer fills.
    void put(char character) noexcept;

    // Writes a NUL-terminated string.
    void text(const char* value) noexcept;

    // Writes at most length bytes from value, stopping at the first NUL byte.
    void text(const char* value, std::size_t length) noexcept;

    // Writes value left-justified within width columns.
    void column(const char* value, std::size_t width) noexcept;

    // Writes value as uppercase hexadecimal with a fixed digit count.
    void hex(std::uint32_t value, std::size_t digits) noexcept;

    // Writes value as uppercase hexadecimal without leading zeros.
    void hexCompact(std::uint32_t value) noexcept;

    // Writes value as decimal with at least minimumDigits digits.
    void dec(std::uint32_t value, std::size_t minimumDigits = 1) noexcept;

    // Writes a CRLF line terminator.
    void line() noexcept;

    // Flushes buffered bytes to the underlying file handle.
    void flush() noexcept;

    // Flushes buffered bytes and closes the underlying file handle.
    void close() noexcept;

private:
    HANDLE _handle{INVALID_HANDLE_VALUE};
    std::size_t _used{0};
    char _buffer[kSinkCapacity]{};
};

// Writes a local timestamp as YYYY-MM-DD HH:MM:SS.
void writeStamp(FileSink& sink, const SYSTEMTIME& timestamp) noexcept;

// Formats a timestamped crash report file path into destination.
void buildCrashFilePath(char* destination,
                        const char* reportDirectory,
                        const char* extension,
                        const SYSTEMTIME& timestamp,
                        std::size_t ordinal) noexcept;

} // namespace crabe::infrastructure::crash

#endif // CRABELOADER_INFRASTRUCTURE_DIAGNOSTICS_CRASH_SINK_HPP_
