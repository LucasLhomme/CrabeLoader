/*
** CrabeLoader
** File description:
** Implements the heap-free buffered Win32 crash report sink and timestamp/path formatters.
** Uses only fixed buffers and WriteFile/CreateFileA so fault-time writes never touch the heap.
** Performs no symbol lookup or stack traversal; those live in crash_stackwalk.cpp.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/diagnostics/crash_sink.hpp"

#include <cstring>

namespace crabe::infrastructure::crash {

void copyLabel(char* destination, std::size_t capacity, std::string_view source) noexcept
{
    if (!destination || capacity == 0)
        return;
    std::size_t length = source.size();
    if (length > capacity - 1)
        length = capacity - 1;
    destination[length] = '\0';
    if (length != 0 && source.data() != nullptr)
        std::memcpy(destination, source.data(), length);
}

bool FileSink::open(const char* path) noexcept
{
    _used = 0;
    _handle = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                          CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    return _handle != INVALID_HANDLE_VALUE;
}

void FileSink::put(char character) noexcept
{
    if (_used == kSinkCapacity)
        flush();
    _buffer[_used++] = character;
}

void FileSink::text(const char* value) noexcept
{
    if (!value)
        return;
    while (*value != '\0')
        put(*value++);
}

void FileSink::text(const char* value, std::size_t length) noexcept
{
    for (std::size_t index = 0; index < length && value[index] != '\0'; ++index)
        put(value[index]);
}

void FileSink::column(const char* value, std::size_t width) noexcept
{
    std::size_t written = 0;
    if (value) {
        while (*value != '\0') {
            put(*value++);
            ++written;
        }
    }
    while (written++ < width)
        put(' ');
}

void FileSink::hex(std::uint32_t value, std::size_t digits) noexcept
{
    static constexpr char kHexDigits[] = "0123456789ABCDEF";
    for (std::size_t index = digits; index-- > 0;)
        put(kHexDigits[(value >> (index * 4)) & 0xFu]);
}

void FileSink::hexCompact(std::uint32_t value) noexcept
{
    static constexpr char kHexDigits[] = "0123456789ABCDEF";
    char scratch[8];
    std::size_t count = 0;
    do {
        scratch[count++] = kHexDigits[value & 0xFu];
        value >>= 4;
    } while (value != 0 && count < sizeof(scratch));
    while (count-- > 0)
        put(scratch[count]);
}

void FileSink::dec(std::uint32_t value, std::size_t minimumDigits) noexcept
{
    char scratch[12];
    std::size_t count = 0;
    do {
        scratch[count++] = static_cast<char>('0' + (value % 10u));
        value /= 10u;
    } while (value != 0 && count < sizeof(scratch));
    while (count < minimumDigits && count < sizeof(scratch))
        scratch[count++] = '0';
    while (count-- > 0)
        put(scratch[count]);
}

void FileSink::line() noexcept
{
    put('\r');
    put('\n');
}

void FileSink::flush() noexcept
{
    if (_handle == INVALID_HANDLE_VALUE || _used == 0) {
        _used = 0;
        return;
    }
    DWORD bytesWritten = 0;
    WriteFile(_handle, _buffer, static_cast<DWORD>(_used), &bytesWritten, nullptr);
    _used = 0;
}

void FileSink::close() noexcept
{
    flush();
    if (_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(_handle);
        _handle = INVALID_HANDLE_VALUE;
    }
}

void writeStamp(FileSink& sink, const SYSTEMTIME& timestamp) noexcept
{
    sink.dec(timestamp.wYear, 4);
    sink.put('-');
    sink.dec(timestamp.wMonth, 2);
    sink.put('-');
    sink.dec(timestamp.wDay, 2);
    sink.put(' ');
    sink.dec(timestamp.wHour, 2);
    sink.put(':');
    sink.dec(timestamp.wMinute, 2);
    sink.put(':');
    sink.dec(timestamp.wSecond, 2);
}

void buildCrashFilePath(char* destination,
                        const char* reportDirectory,
                        const char* extension,
                        const SYSTEMTIME& timestamp,
                        std::size_t ordinal) noexcept
{
    std::size_t position = 0;
    const auto append = [&](const char* part) noexcept {
        while (*part != '\0' && position < MAX_PATH - 1)
            destination[position++] = *part++;
    };
    const auto appendNumber = [&](std::uint32_t value, std::size_t digits) noexcept {
        char scratch[12];
        std::size_t count = 0;
        do {
            scratch[count++] = static_cast<char>('0' + (value % 10u));
            value /= 10u;
        } while (value != 0 && count < sizeof(scratch));
        while (count < digits && count < sizeof(scratch))
            scratch[count++] = '0';
        while (count-- > 0 && position < MAX_PATH - 1)
            destination[position++] = scratch[count];
    };

    append(reportDirectory);
    append("\\crash-");
    appendNumber(timestamp.wYear, 4);
    appendNumber(timestamp.wMonth, 2);
    appendNumber(timestamp.wDay, 2);
    append("-");
    appendNumber(timestamp.wHour, 2);
    appendNumber(timestamp.wMinute, 2);
    appendNumber(timestamp.wSecond, 2);
    if (ordinal != 0) {
        append("-");
        appendNumber(static_cast<std::uint32_t>(ordinal + 1), 1);
    }
    append(extension);
    destination[position] = '\0';
}

} // namespace crabe::infrastructure::crash
