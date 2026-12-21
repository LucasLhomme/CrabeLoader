/*
** CrabeLoader
** File description:
** The Win32 half of the reporter: UEF handler, stack walk, module list, report text and minidump.
** The module list comes from a PEB walk, not Toolhelp, which would take the loader lock.
** Classifies nothing on its own; the pure decision is classifyException in the header.
**
** Authors: @LucasLhomme
*/
#include "infrastructure/diagnostics/crash_reporter.hpp"
#include "infrastructure/hooking/hook_registry.hpp"
#include "shared/build_info.hpp"

#include <windows.h>
#include <dbghelp.h>
#include <intrin.h>

#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>

#if !defined(_M_IX86)
#error "crash_reporter.cpp targets Win32 (x86): CrabeLoader ships as a 32-bit proxy DLL, \
the register dump names EAX/EIP/EBP and the PEB is read from fs:[0x30]."
#endif

#if defined(_MSC_VER)
#pragma comment(lib, "dbghelp.lib")
#endif

namespace crabe::infrastructure {

namespace {

    constexpr std::uint32_t kCppException = 0xE06D7363u;
    constexpr std::uint32_t kClrException = 0xE0434352u;
    constexpr std::uint32_t kFaultSeverityFloor = 0x80000000u;
    constexpr std::uint32_t kRpcFacilityMask = 0xFFFF0000u;
    constexpr std::uint32_t kRpcFacilityPrefix = 0x80010000u;
    constexpr std::uint32_t kRpcSysCallFailed = 0x80010100u;
    constexpr std::uint32_t kRpcDisconnected = 0x80010108u;

} // namespace

const char* describe(ThreadRole role) noexcept
{
    switch (role) {
        case ThreadRole::Script: return "Script";
        case ThreadRole::Render: return "Render";
        case ThreadRole::Window: return "Window";
        case ThreadRole::Worker: return "Worker";
        case ThreadRole::Unknown: break;
    }
    return "Unknown";
}

FilterDecision classifyException(std::uint32_t code,
                                 [[maybe_unused]] bool debuggerPresent) noexcept
{
    if (code < kFaultSeverityFloor)
        return FilterDecision::PassThrough;

    if (code == kCppException || code == kClrException)
        return FilterDecision::PassThrough;

    if (code == static_cast<std::uint32_t>(EXCEPTION_BREAKPOINT) ||
        code == static_cast<std::uint32_t>(EXCEPTION_SINGLE_STEP))
        return FilterDecision::PassThrough;

    // Benign COM/RPC HRESULTs (FACILITY_RPC, e.g. 0x80010100 RPC_E_SYS_CALL_FAILED,
    // 0x80010108 RPC_E_DISCONNECTED).
    if ((code & kRpcFacilityMask) == kRpcFacilityPrefix)
        return FilterDecision::PassThrough;

    return FilterDecision::Report;
}

const char* exceptionName(std::uint32_t code) noexcept
{
    switch (code) {
        case 0xC0000005u: return "EXCEPTION_ACCESS_VIOLATION";
        case 0xC000008Cu: return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
        case 0x80000003u: return "EXCEPTION_BREAKPOINT";
        case 0x80000002u: return "EXCEPTION_DATATYPE_MISALIGNMENT";
        case 0xC000008Du: return "EXCEPTION_FLT_DENORMAL_OPERAND";
        case 0xC000008Eu: return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
        case 0xC000008Fu: return "EXCEPTION_FLT_INEXACT_RESULT";
        case 0xC0000090u: return "EXCEPTION_FLT_INVALID_OPERATION";
        case 0xC0000091u: return "EXCEPTION_FLT_OVERFLOW";
        case 0xC0000092u: return "EXCEPTION_FLT_STACK_CHECK";
        case 0xC0000093u: return "EXCEPTION_FLT_UNDERFLOW";
        case 0xC000001Du: return "EXCEPTION_ILLEGAL_INSTRUCTION";
        case 0xC0000006u: return "EXCEPTION_IN_PAGE_ERROR";
        case 0xC0000094u: return "EXCEPTION_INT_DIVIDE_BY_ZERO";
        case 0xC0000095u: return "EXCEPTION_INT_OVERFLOW";
        case 0xC00000FDu: return "EXCEPTION_STACK_OVERFLOW";
        case 0xC0000025u: return "EXCEPTION_NONCONTINUABLE_EXCEPTION";
        case 0xC0000026u: return "EXCEPTION_INVALID_DISPOSITION";
        case 0x80000004u: return "EXCEPTION_SINGLE_STEP";
        case 0xC0000008u: return "EXCEPTION_INVALID_HANDLE";
        case 0xC0000017u: return "STATUS_NO_MEMORY";
        case 0xC0000409u: return "STATUS_STACK_BUFFER_OVERRUN";
        case 0xC0000374u: return "STATUS_HEAP_CORRUPTION";
        case 0xC0000602u: return "STATUS_FAIL_FAST_EXCEPTION";
        case kRpcSysCallFailed: return "RPC_E_SYS_CALL_FAILED";
        case kRpcDisconnected: return "RPC_E_DISCONNECTED";
        case kCppException: return "C++ EXCEPTION (msvc)";
        case kClrException: return "CLR EXCEPTION (.NET)";
        default: break;
    }
    return "UNKNOWN";
}

bool isPrecededByCallInstruction(const std::uint8_t* bytesBeforeReturn,
                                 std::size_t length) noexcept
{
    if (!bytesBeforeReturn || length == 0)
        return false;

    const auto at = [&](std::size_t back) noexcept -> std::uint8_t {
        return bytesBeforeReturn[length - back];
    };

    // Near relative call: E8 rel32 (5 bytes).
    if (length >= 5 && at(5) == 0xE8u)
        return true;

    // Indirect near call: FF /2 (ModRM.reg == 2).
    // 2 bytes: FF D0..D7 (reg) or FF 10..13/16/17 ([reg], no SIB, no displacement).
    if (length >= 2 && at(2) == 0xFFu) {
        const std::uint8_t modrm = at(1);
        const std::uint8_t mod = (modrm >> 6) & 0x03u;
        const std::uint8_t reg = (modrm >> 3) & 0x07u;
        const std::uint8_t rm = modrm & 0x07u;
        if (reg == 2 && (mod == 3 || (mod == 0 && rm != 4 && rm != 5)))
            return true;
    }

    // 3 bytes: FF 50..53/55..57 disp8 ([reg+disp8]) or FF 14 sib ([sib], base != 5).
    if (length >= 3 && at(3) == 0xFFu) {
        const std::uint8_t modrm = at(2);
        const std::uint8_t mod = (modrm >> 6) & 0x03u;
        const std::uint8_t reg = (modrm >> 3) & 0x07u;
        const std::uint8_t rm = modrm & 0x07u;
        if (reg == 2) {
            if (mod == 1 && rm != 4)
                return true;
            if (mod == 0 && rm == 4 && (at(1) & 0x07u) != 5)
                return true;
        }
    }

    // 4 bytes: FF 54 sib disp8 ([sib+disp8]).
    if (length >= 4 && at(4) == 0xFFu) {
        const std::uint8_t modrm = at(3);
        const std::uint8_t mod = (modrm >> 6) & 0x03u;
        const std::uint8_t reg = (modrm >> 3) & 0x07u;
        const std::uint8_t rm = modrm & 0x07u;
        if (reg == 2 && mod == 1 && rm == 4)
            return true;
    }

    // 6 bytes: FF 15 disp32 ([disp32]) or FF 90..93/95..97 disp32 ([reg+disp32]).
    if (length >= 6 && at(6) == 0xFFu) {
        const std::uint8_t modrm = at(5);
        const std::uint8_t mod = (modrm >> 6) & 0x03u;
        const std::uint8_t reg = (modrm >> 3) & 0x07u;
        const std::uint8_t rm = modrm & 0x07u;
        if (reg == 2 && ((mod == 0 && rm == 5) || (mod == 2 && rm != 4)))
            return true;
    }

    // 7 bytes: FF 94 sib disp32 ([sib+disp32]) or FF 14 sib disp32 ([index*scale+disp32]).
    if (length >= 7 && at(7) == 0xFFu) {
        const std::uint8_t modrm = at(6);
        const std::uint8_t mod = (modrm >> 6) & 0x03u;
        const std::uint8_t reg = (modrm >> 3) & 0x07u;
        const std::uint8_t rm = modrm & 0x07u;
        if (reg == 2) {
            if (mod == 2 && rm == 4)
                return true;
            if (mod == 0 && rm == 4 && (at(5) & 0x07u) == 5)
                return true;
        }
    }

    return false;
}

namespace {

    // Copies source into destination, truncating to capacity and guaranteeing NUL termination.
    void copyLabel(char* dst, std::size_t capacity, std::string_view src) noexcept
    {
        if (!dst || capacity == 0)
            return;
        std::size_t length = src.size();
        if (length > capacity - 1)
            length = capacity - 1;
        dst[length] = '\0';
        if (length != 0 && src.data() != nullptr)
            std::memcpy(dst, src.data(), length);
    }

} // namespace

void BreadcrumbRing::push(std::uint32_t threadId, std::string_view text) noexcept
{
    const std::uint32_t ticket = _pushed.fetch_add(1, std::memory_order_relaxed);
    Slot& slot = _slots[ticket & (kCapacity - 1)];
    slot.threadId = threadId;
    copyLabel(slot.text, kTextCapacity, text);
}

void BreadcrumbRing::push(std::uint32_t threadId, std::string_view text,
                          std::string_view detail) noexcept
{
    const std::uint32_t ticket = _pushed.fetch_add(1, std::memory_order_relaxed);
    Slot& slot = _slots[ticket & (kCapacity - 1)];
    slot.threadId = threadId;

    std::size_t at = 0;
    const auto append = [&](std::string_view part) noexcept {
        for (std::size_t i = 0; i < part.size() && at < kTextCapacity - 1; ++i)
            slot.text[at++] = part[i];
    };

    slot.text[0] = '\0';
    append(text);
    append(detail);
    slot.text[at] = '\0';
}

std::size_t BreadcrumbRing::recorded() const noexcept
{
    const std::uint32_t pushedCount = _pushed.load(std::memory_order_relaxed);
    return pushedCount < kCapacity ? static_cast<std::size_t>(pushedCount) : kCapacity;
}

std::uint32_t BreadcrumbRing::pushed() const noexcept
{
    return _pushed.load(std::memory_order_relaxed);
}

namespace {

    // Converts oldest-first index to slot index using unsigned ring arithmetic.
    std::size_t oldestFirstSlot(std::uint32_t pushedCount, std::size_t held,
                                std::size_t index) noexcept
    {
        const std::uint32_t first = pushedCount - static_cast<std::uint32_t>(held);
        return static_cast<std::size_t>((first + static_cast<std::uint32_t>(index)) &
                                        (BreadcrumbRing::kCapacity - 1));
    }

} // namespace

const char* BreadcrumbRing::text(std::size_t index) const noexcept
{
    const std::size_t held = recorded();
    if (index >= held)
        return "";
    return _slots[oldestFirstSlot(pushed(), held, index)].text;
}

std::uint32_t BreadcrumbRing::threadId(std::size_t index) const noexcept
{
    const std::size_t held = recorded();
    if (index >= held)
        return 0;
    return _slots[oldestFirstSlot(pushed(), held, index)].threadId;
}

void BreadcrumbRing::clear() noexcept
{
    for (Slot& slot : _slots) {
        slot.threadId = 0;
        slot.text[0] = '\0';
    }
    _pushed.store(0, std::memory_order_relaxed);
}

namespace {

    constexpr std::size_t kMaxModules = 256;
    constexpr std::size_t kMaxFrames = 64;
    constexpr std::size_t kMinWalkFramesBeforeScan = 4;
    constexpr std::size_t kMaxRawScanFrames = 32;
    constexpr std::size_t kMaxStackScanBytes = 64u * 1024u;
    constexpr std::uintptr_t kMinUserAddress = 0x10000u;
    constexpr DWORD kReadableProtectMask =
        PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
        PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    constexpr DWORD kExecutableProtectMask =
        PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    constexpr std::size_t kModuleNameCapacity = 64;
    constexpr std::size_t kSymbolNameCapacity = 384;
    constexpr std::size_t kVersionCapacity = 32;
    constexpr std::size_t kSinkCapacity = 8192;

    struct ThreadSlot {
        std::atomic<std::uint32_t> threadId{0};
        std::atomic<std::uint8_t> role{static_cast<std::uint8_t>(ThreadRole::Unknown)};
        char activeMod[CrashReporter::kLabelCapacity]{};
        char activeHook[CrashReporter::kLabelCapacity]{};
    };

    struct ModuleEntry {
        std::uintptr_t base{0};
        std::uint32_t size{0};
        char name[kModuleNameCapacity]{};
    };

    struct RegisteredMod {
        char id[CrashReporter::kLabelCapacity]{};
        char version[kVersionCapacity]{};
        bool loaded{false};
    };

    struct UnicodeStringLite {
        USHORT length;
        USHORT maximumLength;
        wchar_t* buffer;
    };

    struct LdrEntry {
        LIST_ENTRY inLoadOrderLinks;
        LIST_ENTRY inMemoryOrderLinks;
        LIST_ENTRY inInitializationOrderLinks;
        void* dllBase;
        void* entryPoint;
        ULONG sizeOfImage;
        UnicodeStringLite fullDllName;
        UnicodeStringLite baseDllName;
    };

    struct LdrData {
        ULONG length;
        BOOLEAN initialized;
        void* ssHandle;
        LIST_ENTRY inLoadOrderModuleList;
        LIST_ENTRY inMemoryOrderModuleList;
        LIST_ENTRY inInitializationOrderModuleList;
    };

    struct PebLite {
        BYTE inheritedAddressSpace;
        BYTE readImageFileExecOptions;
        BYTE beingDebugged;
        BYTE spareBool;
        void* mutant;
        void* imageBaseAddress;
        LdrData* ldr;
    };

    ThreadSlot g_threads[CrashReporter::kMaxThreadSlots];
    ModuleEntry g_modules[kMaxModules];
    std::atomic<std::size_t> g_moduleCount{0};

    RegisteredMod g_mods[CrashReporter::kMaxRegisteredMods];
    std::atomic<std::size_t> g_modCount{0};

    HookAttribution g_hookTable[kMaxAttributedHooks];

    BreadcrumbRing g_breadcrumbs;

    char g_reportDirectory[MAX_PATH]{};
    char g_reportPath[MAX_PATH]{};
    char g_dumpPath[MAX_PATH]{};
    char g_stackOverflowPath[MAX_PATH]{};
    char g_processPath[MAX_PATH]{};

    char g_profileId[CrashReporter::kLabelCapacity]{};
    char g_profileName[CrashReporter::kLabelCapacity]{};
    std::uint32_t g_profileTimeDateStamp{0};
    std::uint32_t g_profileSizeOfImage{0};
    std::uint32_t g_profileCheckSum{0};
    std::atomic<bool> g_profileKnown{false};

    std::atomic<bool> g_installed{false};
    std::atomic<bool> g_symbolsReady{false};
    std::atomic<bool> g_inHandler{false};
    std::atomic<bool> g_stackOverflowReported{false};
    std::atomic<std::size_t> g_reportsWritten{0};

    std::atomic<std::uint32_t> g_lastCode{0};
    std::atomic<std::uintptr_t> g_lastAddress{0};
    std::atomic<std::uint32_t> g_lastThread{0};

    void* g_vectoredHandle{nullptr};
    std::atomic<LPTOP_LEVEL_EXCEPTION_FILTER> g_previousFilter{nullptr};

    CONTEXT g_walkContext{};
    STACKFRAME64 g_walkFrame{};
    std::uintptr_t g_seenFrames[kMaxFrames]{};
    alignas(8) char g_symbolStorage[sizeof(SYMBOL_INFO) + kSymbolNameCapacity]{};
    IMAGEHLP_LINE64 g_lineInfo{};

    class FileSink final {
    public:
        bool open(const char* path) noexcept
        {
            _used = 0;
            _handle = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            return _handle != INVALID_HANDLE_VALUE;
        }

        void put(char c) noexcept
        {
            if (_used == kSinkCapacity)
                flush();
            _buffer[_used++] = c;
        }

        void text(const char* s) noexcept
        {
            if (!s)
                return;
            while (*s != '\0')
                put(*s++);
        }

        void text(const char* s, std::size_t length) noexcept
        {
            for (std::size_t i = 0; i < length && s[i] != '\0'; ++i)
                put(s[i]);
        }

        // Left-justified in width columns to align report labels.
        void column(const char* s, std::size_t width) noexcept
        {
            std::size_t written = 0;
            if (s) {
                while (*s != '\0') {
                    put(*s++);
                    ++written;
                }
            }
            while (written++ < width)
                put(' ');
        }

        void hex(std::uint32_t value, std::size_t digits) noexcept
        {
            static const char kDigits[] = "0123456789ABCDEF";
            for (std::size_t i = digits; i-- > 0;)
                put(kDigits[(value >> (i * 4)) & 0xFu]);
        }

        // Emits hexadecimal value without leading zeros.
        void hexCompact(std::uint32_t value) noexcept
        {
            static const char kDigits[] = "0123456789ABCDEF";
            char scratch[8];
            std::size_t count = 0;
            do {
                scratch[count++] = kDigits[value & 0xFu];
                value >>= 4;
            } while (value != 0 && count < sizeof(scratch));
            while (count-- > 0)
                put(scratch[count]);
        }

        void dec(std::uint32_t value, std::size_t minimumDigits = 1) noexcept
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

        void line() noexcept
        {
            put('\r');
            put('\n');
        }

        void flush() noexcept
        {
            if (_handle == INVALID_HANDLE_VALUE || _used == 0) {
                _used = 0;
                return;
            }
            DWORD written = 0;
            WriteFile(_handle, _buffer, static_cast<DWORD>(_used), &written, nullptr);
            _used = 0;
        }

        void close() noexcept
        {
            flush();
            if (_handle != INVALID_HANDLE_VALUE) {
                CloseHandle(_handle);
                _handle = INVALID_HANDLE_VALUE;
            }
        }

    private:
        HANDLE _handle{INVALID_HANDLE_VALUE};
        std::size_t _used{0};
        char _buffer[kSinkCapacity]{};
    };

    FileSink g_sink;

    ThreadSlot* findSlot(std::uint32_t threadId) noexcept
    {
        for (ThreadSlot& slot : g_threads) {
            if (slot.threadId.load(std::memory_order_acquire) == threadId)
                return &slot;
        }
        return nullptr;
    }

    // Finds or claims a free thread slot for the current thread ID.
    ThreadSlot* claimSlot() noexcept
    {
        const std::uint32_t threadId = GetCurrentThreadId();
        if (ThreadSlot* existing = findSlot(threadId))
            return existing;

        for (ThreadSlot& slot : g_threads) {
            std::uint32_t empty = 0;
            if (slot.threadId.compare_exchange_strong(empty, threadId,
                                                      std::memory_order_acq_rel))
                return &slot;
        }
        return nullptr;
    }

    void narrowName(char* destination, std::size_t capacity,
                    const UnicodeStringLite& source) noexcept
    {
        destination[0] = '\0';
        if (!source.buffer || source.length == 0)
            return;

        std::size_t count = source.length / sizeof(wchar_t);
        if (count > capacity - 1)
            count = capacity - 1;

        destination[count] = '\0';
        for (std::size_t i = 0; i < count; ++i) {
            const wchar_t wide = source.buffer[i];
            destination[i] = (wide > 0 && wide < 0x80) ? static_cast<char>(wide) : '?';
        }
    }

    void snapshotModulesUnguarded() noexcept
    {
        const auto* peb =
            reinterpret_cast<const PebLite*>(static_cast<std::uintptr_t>(__readfsdword(0x30)));
        if (!peb || !peb->ldr)
            return;

        const LIST_ENTRY* head = &peb->ldr->inMemoryOrderModuleList;
        std::size_t count = 0;

        for (const LIST_ENTRY* node = head->Flink;
             node != nullptr && node != head && count < kMaxModules;
             node = node->Flink) {
            const auto* entry = reinterpret_cast<const LdrEntry*>(
                reinterpret_cast<const unsigned char*>(node) -
                offsetof(LdrEntry, inMemoryOrderLinks));

            if (!entry->dllBase || entry->sizeOfImage == 0)
                continue;

            ModuleEntry& module = g_modules[count];
            module.base = reinterpret_cast<std::uintptr_t>(entry->dllBase);
            module.size = entry->sizeOfImage;
            narrowName(module.name, kModuleNameCapacity, entry->baseDllName);
            ++count;
        }

        g_moduleCount.store(count, std::memory_order_release);
    }

    // Safely snapshots modules without taking loader lock.
    void snapshotModules() noexcept
    {
        __try {
            snapshotModulesUnguarded();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    const ModuleEntry* findModule(std::uintptr_t address) noexcept
    {
        const std::size_t count = g_moduleCount.load(std::memory_order_acquire);
        for (std::size_t i = 0; i < count; ++i) {
            const ModuleEntry& module = g_modules[i];
            if (address >= module.base && address < module.base + module.size)
                return &module;
        }
        return nullptr;
    }

    // Writes formatted module-relative or raw address to the sink.
    void writeAddress(FileSink& sink, std::uintptr_t address) noexcept
    {
        const ModuleEntry* module = findModule(address);
        if (module) {
            sink.text(module->name);
            sink.text("+0x");
            sink.hex(static_cast<std::uint32_t>(address - module->base), 8);
            return;
        }
        sink.text("<no-module>+0x");
        sink.hex(static_cast<std::uint32_t>(address), 8);
    }

    void writeStamp(FileSink& sink, const SYSTEMTIME& now) noexcept
    {
        sink.dec(now.wYear, 4);
        sink.put('-');
        sink.dec(now.wMonth, 2);
        sink.put('-');
        sink.dec(now.wDay, 2);
        sink.put(' ');
        sink.dec(now.wHour, 2);
        sink.put(':');
        sink.dec(now.wMinute, 2);
        sink.put(':');
        sink.dec(now.wSecond, 2);
    }

    // Formats a timestamped crash report file path into destination buffer.
    void buildPath(char* destination, const char* extension, const SYSTEMTIME& now,
                   std::size_t ordinal) noexcept
    {
        std::size_t at = 0;
        const auto append = [&](const char* text) noexcept {
            while (*text != '\0' && at < MAX_PATH - 1)
                destination[at++] = *text++;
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
            while (count-- > 0 && at < MAX_PATH - 1)
                destination[at++] = scratch[count];
        };

        append(g_reportDirectory);
        append("\\crash-");
        appendNumber(now.wYear, 4);
        appendNumber(now.wMonth, 2);
        appendNumber(now.wDay, 2);
        append("-");
        appendNumber(now.wHour, 2);
        appendNumber(now.wMinute, 2);
        appendNumber(now.wSecond, 2);
        if (ordinal != 0) {
            append("-");
            appendNumber(static_cast<std::uint32_t>(ordinal + 1), 1);
        }
        append(extension);
        destination[at] = '\0';
    }

    void writeRegisters(FileSink& sink, const CONTEXT& context) noexcept
    {
        const auto pair = [&](const char* name, DWORD value) noexcept {
            sink.text(name);
            sink.put('=');
            sink.hex(value, 8);
        };
        const auto segment = [&](const char* name, DWORD value) noexcept {
            sink.text(name);
            sink.put('=');
            sink.hex(value, 4);
        };

        sink.text("  ");
        pair("EAX", context.Eax); sink.put(' ');
        pair("EBX", context.Ebx); sink.put(' ');
        pair("ECX", context.Ecx); sink.put(' ');
        pair("EDX", context.Edx);
        sink.line();

        sink.text("  ");
        pair("ESI", context.Esi); sink.put(' ');
        pair("EDI", context.Edi); sink.put(' ');
        pair("EBP", context.Ebp); sink.put(' ');
        pair("ESP", context.Esp);
        sink.line();

        sink.text("  ");
        pair("EIP", context.Eip); sink.put(' ');
        pair("EFL", context.EFlags);
        sink.line();

        sink.text("  ");
        segment("CS", context.SegCs); sink.put(' ');
        segment("SS", context.SegSs); sink.put(' ');
        segment("DS", context.SegDs); sink.put(' ');
        segment("ES", context.SegEs); sink.put(' ');
        segment("FS", context.SegFs); sink.put(' ');
        segment("GS", context.SegGs);
        sink.line();
    }

    void writeSymbol(FileSink& sink, HANDLE process, std::uintptr_t address) noexcept
    {
        if (!g_symbolsReady.load(std::memory_order_acquire))
            return;

        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(g_symbolStorage);
        std::memset(g_symbolStorage, 0, sizeof(g_symbolStorage));
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = static_cast<ULONG>(kSymbolNameCapacity - 1);

        DWORD64 displacement = 0;
        if (SymFromAddr(process, address, &displacement, symbol) &&
            isAcceptableSymbolDisplacement(displacement)) {
            sink.text("  ");
            sink.text(symbol->Name);
            if (displacement != 0) {
                sink.text("+0x");
                sink.hexCompact(static_cast<std::uint32_t>(displacement));
            }
        }

        std::memset(&g_lineInfo, 0, sizeof(g_lineInfo));
        g_lineInfo.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
        DWORD lineDisplacement = 0;
        if (SymGetLineFromAddr64(process, address, &lineDisplacement, &g_lineInfo)) {
            sink.text("  [");
            sink.text(g_lineInfo.FileName);
            sink.put(':');
            sink.dec(g_lineInfo.LineNumber);
            sink.put(']');
        }
    }

    bool isPageReadable(const MEMORY_BASIC_INFORMATION& mbi) noexcept
    {
        return mbi.State == MEM_COMMIT &&
               (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0 &&
               (mbi.Protect & kReadableProtectMask) != 0;
    }

    bool isPageExecutable(const MEMORY_BASIC_INFORMATION& mbi) noexcept
    {
        return mbi.State == MEM_COMMIT &&
               (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0 &&
               (mbi.Protect & kExecutableProtectMask) != 0;
    }

    bool tryReadPtr(std::uintptr_t address, std::uintptr_t& out) noexcept
    {
        __try {
            out = *reinterpret_cast<const std::uintptr_t*>(address);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    bool tryReadBytes(std::uintptr_t address, std::uint8_t* out, std::size_t length) noexcept
    {
        __try {
            std::memcpy(out, reinterpret_cast<const void*>(address), length);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    bool containsFrame(std::size_t count, std::uintptr_t address) noexcept
    {
        for (std::size_t i = 0; i < count; ++i) {
            if (g_seenFrames[i] == address)
                return true;
        }
        return false;
    }

    // Checks whether address lies in a committed, executable page, caching the last region.
    bool isAddressExecutable(std::uintptr_t address,
                             std::uintptr_t& cachedStart,
                             std::uintptr_t& cachedEnd) noexcept
    {
        if (address >= cachedStart && address < cachedEnd)
            return true;

        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(address), &mbi, sizeof(mbi)) == 0)
            return false;
        if (!isPageExecutable(mbi))
            return false;

        cachedStart = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        cachedEnd = cachedStart + mbi.RegionSize;
        return address >= cachedStart && address < cachedEnd;
    }

    // Bounded raw stack scan fallback for frames missed by StackWalk64 (e.g. FPO binaries).
    void writeRawStackScan(FileSink& sink, HANDLE process, const CONTEXT& context,
                           std::size_t walkedCount) noexcept
    {
        std::uintptr_t cursor = context.Esp;
        const std::uintptr_t alignMask = alignof(std::uintptr_t) - 1;
        if ((cursor & alignMask) != 0)
            cursor = (cursor + alignMask) & ~alignMask;

        const std::uintptr_t maxAddr = std::numeric_limits<std::uintptr_t>::max();
        const std::uintptr_t scanEnd = (maxAddr - cursor < kMaxStackScanBytes)
                                           ? maxAddr
                                           : (cursor + kMaxStackScanBytes);

        std::size_t seenCount = walkedCount;
        std::size_t rawFound = 0;
        std::uintptr_t execStart = 0;
        std::uintptr_t execEnd = 0;

        while (cursor < scanEnd && rawFound < kMaxRawScanFrames && seenCount < kMaxFrames) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<const void*>(cursor), &mbi, sizeof(mbi)) == 0)
                break;
            if (!isPageReadable(mbi))
                break;

            const auto regionBase = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
            std::uintptr_t regionEnd = regionBase + mbi.RegionSize;
            if (regionEnd < regionBase || regionEnd > scanEnd)
                regionEnd = scanEnd;

            for (; cursor + sizeof(std::uintptr_t) <= regionEnd &&
                   rawFound < kMaxRawScanFrames && seenCount < kMaxFrames;
                 cursor += sizeof(std::uintptr_t)) {
                std::uintptr_t candidate = 0;
                if (!tryReadPtr(cursor, candidate))
                    break;
                if (candidate < kMinUserAddress || containsFrame(seenCount, candidate))
                    continue;

                const ModuleEntry* module = findModule(candidate);
                if (!module)
                    continue;

                const std::uintptr_t offset = candidate - module->base;
                if (offset < 2)
                    continue;

                const std::size_t avail = offset < kMaxCallSiteBytes
                                              ? static_cast<std::size_t>(offset)
                                              : kMaxCallSiteBytes;
                if (!isAddressExecutable(candidate - 1, execStart, execEnd))
                    continue;

                // Ensure the preceding bytes of a call instruction do not cross into an
                // unmapped or non-executable page.
                const std::uintptr_t siteStart = candidate - avail;
                if (siteStart < execStart && !isAddressExecutable(siteStart, execStart, execEnd))
                    continue;

                std::uint8_t callBytes[kMaxCallSiteBytes]{};
                if (!tryReadBytes(siteStart, callBytes, avail))
                    continue;
                if (!isPrecededByCallInstruction(callBytes, avail))
                    continue;

                if (rawFound == 0) {
                    sink.text("  [raw stack scan fallback -- possible FPO]");
                    sink.line();
                }

                g_seenFrames[seenCount++] = candidate;
                sink.text("  ~");
                sink.dec(static_cast<std::uint32_t>(rawFound), 2);
                sink.put(' ');
                writeAddress(sink, candidate);
                writeSymbol(sink, process, candidate);
                sink.line();
                ++rawFound;
            }
        }
    }

    void writeStack(FileSink& sink, const CONTEXT& context) noexcept
    {
        std::memcpy(&g_walkContext, &context, sizeof(CONTEXT));
        std::memset(&g_walkFrame, 0, sizeof(g_walkFrame));

        g_walkFrame.AddrPC.Offset = g_walkContext.Eip;
        g_walkFrame.AddrPC.Mode = AddrModeFlat;
        g_walkFrame.AddrFrame.Offset = g_walkContext.Ebp;
        g_walkFrame.AddrFrame.Mode = AddrModeFlat;
        g_walkFrame.AddrStack.Offset = g_walkContext.Esp;
        g_walkFrame.AddrStack.Mode = AddrModeFlat;

        HANDLE process = GetCurrentProcess();
        HANDLE thread = GetCurrentThread();
        std::size_t walkedCount = 0;

        for (std::size_t depth = 0; depth < kMaxFrames; ++depth) {
            if (!StackWalk64(IMAGE_FILE_MACHINE_I386, process, thread, &g_walkFrame,
                             &g_walkContext, nullptr, SymFunctionTableAccess64,
                             SymGetModuleBase64, nullptr))
                break;

            const auto pc = static_cast<std::uintptr_t>(g_walkFrame.AddrPC.Offset);
            if (pc == 0)
                break;

            g_seenFrames[walkedCount++] = pc;

            sink.text("  #");
            sink.dec(static_cast<std::uint32_t>(depth), 2);
            sink.put(' ');
            writeAddress(sink, pc);
            writeSymbol(sink, process, pc);
            sink.line();
        }

        if (walkedCount < kMinWalkFramesBeforeScan)
            writeRawStackScan(sink, process, context, walkedCount);
    }

    void writeLoaderContext(FileSink& sink, std::uint32_t faultingThread) noexcept
    {
        const ThreadSlot* slot = findSlot(faultingThread);

        sink.column("Active mod", 14);
        sink.text(": ");
        sink.text((slot && slot->activeMod[0] != '\0') ? slot->activeMod : "(none)");
        sink.line();

        sink.column("Active hook", 14);
        sink.text(": ");
        sink.text((slot && slot->activeHook[0] != '\0') ? slot->activeHook : "(none)");
        sink.line();

        sink.column("Thread role", 14);
        sink.text(": ");
        sink.text(describe(slot ? static_cast<ThreadRole>(slot->role.load(std::memory_order_acquire))
                                : ThreadRole::Unknown));
        sink.line();
    }

    void writeBreadcrumbs(FileSink& sink) noexcept
    {
        const std::size_t held = g_breadcrumbs.recorded();
        const std::uint32_t total = g_breadcrumbs.pushed();

        sink.text("Breadcrumbs   : ");
        sink.dec(static_cast<std::uint32_t>(held));
        sink.text(" held of ");
        sink.dec(total);
        sink.text(" pushed (oldest first)");
        sink.line();

        if (held == 0) {
            sink.text("  (none)");
            sink.line();
            return;
        }

        for (std::size_t i = 0; i < held; ++i) {
            sink.text("  [tid ");
            sink.dec(g_breadcrumbs.threadId(i));
            sink.text("] ");
            sink.text(g_breadcrumbs.text(i), BreadcrumbRing::kTextCapacity);
            sink.line();
        }
    }

    void writeMods(FileSink& sink) noexcept
    {
        const std::size_t count = g_modCount.load(std::memory_order_acquire);
        if (count == 0) {
            sink.text("  (no mod has been registered with the reporter)");
            sink.line();
            return;
        }
        for (std::size_t i = 0; i < count; ++i) {
            sink.text("  [");
            sink.dec(static_cast<std::uint32_t>(i + 1), 2);
            sink.text("] ");
            sink.column(g_mods[i].id, CrashReporter::kLabelCapacity / 2);
            sink.put(' ');
            sink.column(g_mods[i].version[0] != '\0' ? g_mods[i].version : "(no version)", 16);
            sink.text(g_mods[i].loaded ? " loaded" : " FAILED TO RUN");
            sink.line();
        }
    }

    // Writes registered hooks from the lock-free crash mirror.
    void writeHooks(FileSink& sink) noexcept
    {
        const std::size_t count = crashAttributionTable(g_hookTable, kMaxAttributedHooks);
        if (count == 0) {
            sink.text("  (no hook was registered -- either none had been installed yet, or the "
                      "crash came before the loader got that far)");
            sink.line();
            return;
        }
        for (std::size_t i = 0; i < count; ++i) {
            sink.text("  ");
            writeAddress(sink, g_hookTable[i].target);
            sink.text(" +");
            sink.dec(static_cast<std::uint32_t>(g_hookTable[i].stolenBytes), 2);
            sink.text(" owner=");
            sink.column(g_hookTable[i].owner, 20);
            sink.put(' ');
            sink.text(g_hookTable[i].name, HookAttribution::kTextCapacity);
            sink.line();
        }
    }

    void writeThreadTable(FileSink& sink) noexcept
    {
        bool any = false;
        for (const ThreadSlot& slot : g_threads) {
            const std::uint32_t threadId = slot.threadId.load(std::memory_order_acquire);
            if (threadId == 0)
                continue;
            any = true;
            sink.text("  tid ");
            sink.dec(threadId);
            sink.text(" role=");
            sink.column(describe(static_cast<ThreadRole>(slot.role.load(std::memory_order_acquire))), 8);
            sink.text(" mod='");
            sink.text(slot.activeMod, CrashReporter::kLabelCapacity);
            sink.text("' hook='");
            sink.text(slot.activeHook, CrashReporter::kLabelCapacity);
            sink.put('\'');
            sink.line();
        }
        if (!any) {
            sink.text("  (no thread declared a role)");
            sink.line();
        }
    }

    void writeModules(FileSink& sink) noexcept
    {
        const std::size_t count = g_moduleCount.load(std::memory_order_acquire);
        for (std::size_t i = 0; i < count; ++i) {
            sink.text("  ");
            sink.hex(static_cast<std::uint32_t>(g_modules[i].base), 8);
            sink.text(" size 0x");
            sink.hex(g_modules[i].size, 8);
            sink.text("  ");
            sink.text(g_modules[i].name);
            sink.line();
        }
        if (count == 0) {
            sink.text("  (the module list could not be read)");
            sink.line();
        }
    }

    void writeReportHeader(FileSink& sink, const char* source, const SYSTEMTIME& now) noexcept
    {
        sink.text("=== CrabeLoader crash report ===");
        sink.line();

        sink.column("Loader", 14);
        sink.text(": v");
        sink.text(crabe::build::label().data());
        sink.text(" (built ");
        sink.text(crabe::build::time().data());
        sink.text(", commit ");
        sink.text(crabe::build::commit().data());
        sink.put(')');
        sink.line();

        sink.column("Report time", 14);
        sink.text(": ");
        writeStamp(sink, now);
        sink.line();

        sink.column("Reported by", 14);
        sink.text(": ");
        sink.text(source);
        sink.line();

        sink.column("Process", 14);
        sink.text(": ");
        sink.text(g_processPath);
        sink.text(" (pid ");
        sink.dec(GetCurrentProcessId());
        sink.put(')');
        sink.line();

        sink.column("Game profile", 14);
        sink.text(": ");
        if (g_profileKnown.load(std::memory_order_acquire) && g_profileId[0] != '\0') {
            sink.text(g_profileId);
            sink.text(" \"");
            sink.text(g_profileName);
            sink.put('"');
        } else if (g_profileKnown.load(std::memory_order_acquire)) {
            sink.text("(none -- this build is not in the profile table; the loader ran degraded)");
        } else {
            sink.text("(not detected -- the crash happened before detection ran)");
        }
        sink.line();

        sink.column("Game identity", 14);
        sink.text(": TimeDateStamp 0x");
        sink.hex(g_profileTimeDateStamp, 8);
        sink.text("  SizeOfImage 0x");
        sink.hex(g_profileSizeOfImage, 8);
        sink.text("  CheckSum 0x");
        sink.hex(g_profileCheckSum, 8);
        sink.line();
        sink.line();
    }

    void writeExceptionSummary(FileSink& sink, const EXCEPTION_RECORD& record,
                               std::uint32_t faultingThread) noexcept
    {
        sink.text("--- Exception ---");
        sink.line();

        sink.column("Code", 14);
        sink.text(": 0x");
        sink.hex(record.ExceptionCode, 8);
        sink.text(" (");
        sink.text(exceptionName(record.ExceptionCode));
        sink.put(')');
        sink.line();

        sink.column("Address", 14);
        sink.text(": ");
        writeAddress(sink, reinterpret_cast<std::uintptr_t>(record.ExceptionAddress));
        sink.line();

        HookAttribution covering{};
        if (crashAttribution(reinterpret_cast<std::uintptr_t>(record.ExceptionAddress), covering)) {
            sink.column("In hook", 14);
            sink.text(": ");
            sink.text(covering.name, HookAttribution::kTextCapacity);
            sink.text(" owned by '");
            sink.text(covering.owner, HookAttribution::kTextCapacity);
            sink.text("' (patched 0x");
            sink.hex(static_cast<std::uint32_t>(covering.target), 8);
            sink.text(" +");
            sink.dec(static_cast<std::uint32_t>(covering.stolenBytes));
            sink.text(" bytes)");
            sink.line();
        }

        if ((record.ExceptionCode == static_cast<DWORD>(EXCEPTION_ACCESS_VIOLATION) ||
             record.ExceptionCode == static_cast<DWORD>(EXCEPTION_IN_PAGE_ERROR)) &&
            record.NumberParameters >= 2) {
            sink.column("Access", 14);
            sink.text(": ");
            switch (record.ExceptionInformation[0]) {
                case 0: sink.text("read from 0x"); break;
                case 1: sink.text("write to 0x"); break;
                case 8: sink.text("execute at 0x"); break;
                default: sink.text("unknown operation at 0x"); break;
            }
            sink.hex(static_cast<std::uint32_t>(record.ExceptionInformation[1]), 8);
            sink.line();
        }

        sink.column("Thread", 14);
        sink.text(": ");
        sink.dec(faultingThread);
        sink.line();
        sink.line();
    }

    void writeReport(const EXCEPTION_RECORD& record, const CONTEXT& context,
                     const char* source, const SYSTEMTIME& now) noexcept
    {
        if (!g_sink.open(g_reportPath))
            return;

        FileSink& sink = g_sink;
        const std::uint32_t faultingThread = GetCurrentThreadId();

        writeReportHeader(sink, source, now);
        writeExceptionSummary(sink, record, faultingThread);

        sink.text("--- Loader context ---");
        sink.line();
        writeLoaderContext(sink, faultingThread);
        writeBreadcrumbs(sink);
        sink.line();

        sink.text("--- Loaded mods ---");
        sink.line();
        writeMods(sink);
        sink.line();

        sink.text("--- Installed hooks (module+RVA +bytes) ---");
        sink.line();
        writeHooks(sink);
        sink.line();

        sink.text("--- Registers ---");
        sink.line();
        writeRegisters(sink, context);
        sink.line();

        sink.text("--- Stack (module+RVA; symbols ");
        sink.text(g_symbolsReady.load(std::memory_order_acquire) ? "on" : "off");
        sink.text(") ---");
        sink.line();
        writeStack(sink, context);
        sink.line();

        sink.text("--- Loader threads ---");
        sink.line();
        writeThreadTable(sink);
        sink.line();

        sink.text("--- Modules (");
        sink.dec(static_cast<std::uint32_t>(g_moduleCount.load(std::memory_order_acquire)));
        sink.text(") ---");
        sink.line();
        writeModules(sink);
        sink.line();

        sink.column("Minidump", 14);
        sink.text(": ");
        sink.text(g_dumpPath);
        sink.line();
        sink.text("=== end of report ===");
        sink.line();

        sink.close();
    }

    void writeMinidump(EXCEPTION_POINTERS* pointers) noexcept
    {
        HANDLE rawFile = CreateFileA(g_dumpPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (rawFile == INVALID_HANDLE_VALUE)
            return;

        std::unique_ptr<void, decltype(&::CloseHandle)> file(rawFile, &::CloseHandle);

        MINIDUMP_EXCEPTION_INFORMATION information{};
        information.ThreadId = GetCurrentThreadId();
        information.ExceptionPointers = pointers;
        information.ClientPointers = FALSE;

        const auto type = static_cast<MINIDUMP_TYPE>(
            MiniDumpWithIndirectlyReferencedMemory | MiniDumpScanMemory |
            MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);

        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file.get(), type,
                          pointers ? &information : nullptr, nullptr, nullptr);
    }

    bool alreadyReported(const EXCEPTION_RECORD& record) noexcept
    {
        const auto address = reinterpret_cast<std::uintptr_t>(record.ExceptionAddress);
        const std::uint32_t thread = GetCurrentThreadId();
        return g_lastCode.load(std::memory_order_acquire) == record.ExceptionCode &&
               g_lastAddress.load(std::memory_order_acquire) == address &&
               g_lastThread.load(std::memory_order_acquire) == thread;
    }

    // Minimal low-stack report for EXCEPTION_STACK_OVERFLOW.
    // Avoids StackWalk64, DbgHelp symbols and MiniDumpWriteDump, and does not
    // consume the UEF kMaxReports quota.
    void writeStackOverflowReport(const EXCEPTION_RECORD& record,
                                  const CONTEXT& context,
                                  const SYSTEMTIME& now) noexcept
    {
        if (!g_sink.open(g_stackOverflowPath))
            return;

        FileSink& sink = g_sink;
        const std::uint32_t faultingThread = GetCurrentThreadId();

        writeReportHeader(sink, "vectored handler (stack overflow)", now);
        writeExceptionSummary(sink, record, faultingThread);

        sink.text("--- Loader context ---");
        sink.line();
        writeLoaderContext(sink, faultingThread);
        writeBreadcrumbs(sink);
        sink.line();

        sink.text("--- Registers ---");
        sink.line();
        writeRegisters(sink, context);
        sink.line();

        sink.text("=== end of report ===");
        sink.line();

        sink.close();
    }

    void reportStackOverflow(EXCEPTION_POINTERS* pointers) noexcept
    {
        if (!pointers || !pointers->ExceptionRecord || !pointers->ContextRecord)
            return;
        if (!g_installed.load(std::memory_order_acquire))
            return;
        if (g_stackOverflowReported.exchange(true, std::memory_order_acq_rel))
            return;
        if (g_inHandler.exchange(true, std::memory_order_acq_rel))
            return;

        SYSTEMTIME now{};
        GetLocalTime(&now);
        buildPath(g_stackOverflowPath, "-stackoverflow.txt", now, 0);

        __try {
            writeStackOverflowReport(*pointers->ExceptionRecord, *pointers->ContextRecord, now);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_sink.close();
        }

        g_inHandler.store(false, std::memory_order_release);
    }

    void reportNow(EXCEPTION_POINTERS* pointers, const char* source) noexcept
    {
        if (!pointers || !pointers->ExceptionRecord || !pointers->ContextRecord)
            return;
        if (!g_installed.load(std::memory_order_acquire))
            return;

        const EXCEPTION_RECORD& record = *pointers->ExceptionRecord;

        if (g_reportsWritten.load(std::memory_order_acquire) >= CrashReporter::kMaxReports)
            return;
        if (alreadyReported(record))
            return;

        if (g_inHandler.exchange(true, std::memory_order_acq_rel))
            return;

        const std::size_t ordinal = g_reportsWritten.load(std::memory_order_acquire);
        if (ordinal >= CrashReporter::kMaxReports || alreadyReported(record)) {
            g_inHandler.store(false, std::memory_order_release);
            return;
        }

        g_lastCode.store(record.ExceptionCode, std::memory_order_release);
        g_lastAddress.store(reinterpret_cast<std::uintptr_t>(record.ExceptionAddress),
                            std::memory_order_release);
        g_lastThread.store(GetCurrentThreadId(), std::memory_order_release);

        SYSTEMTIME now{};
        GetLocalTime(&now);
        buildPath(g_reportPath, ".txt", now, ordinal);
        buildPath(g_dumpPath, ".dmp", now, ordinal);

        snapshotModules();

        __try {
            writeReport(record, *pointers->ContextRecord, source, now);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_sink.close();
        }

        __try {
            writeMinidump(pointers);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }

        g_reportsWritten.fetch_add(1, std::memory_order_acq_rel);
        g_inHandler.store(false, std::memory_order_release);
    }

    LONG CALLBACK vectoredHandler(EXCEPTION_POINTERS* pointers) noexcept
    {
        if (!pointers || !pointers->ExceptionRecord)
            return EXCEPTION_CONTINUE_SEARCH;

        // Only capture EXCEPTION_STACK_OVERFLOW here because it may terminate before UEF runs.
        // All other first-chance exceptions pass straight through untouched.
        if (pointers->ExceptionRecord->ExceptionCode !=
            static_cast<DWORD>(EXCEPTION_STACK_OVERFLOW))
            return EXCEPTION_CONTINUE_SEARCH;

        reportStackOverflow(pointers);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    LONG WINAPI unhandledFilter(EXCEPTION_POINTERS* pointers) noexcept
    {
        if (pointers && pointers->ExceptionRecord &&
            classifyException(pointers->ExceptionRecord->ExceptionCode,
                              IsDebuggerPresent() != FALSE) == FilterDecision::Report) {
            reportNow(pointers, "unhandled exception filter");
        }

        const LPTOP_LEVEL_EXCEPTION_FILTER previous =
            g_previousFilter.load(std::memory_order_acquire);
        if (previous && previous != &unhandledFilter)
            return previous(pointers);
        return EXCEPTION_EXECUTE_HANDLER;
    }

} // namespace

bool CrashReporter::install(const char* reportDirectory) noexcept
{
    if (g_installed.load(std::memory_order_acquire))
        return true;

    copyLabel(g_reportDirectory, MAX_PATH, reportDirectory ? reportDirectory : ".");

    std::size_t length = std::strlen(g_reportDirectory);
    while (length > 1 && (g_reportDirectory[length - 1] == '\\' ||
                          g_reportDirectory[length - 1] == '/')) {
        g_reportDirectory[--length] = '\0';
    }
    for (std::size_t i = 0; i < length; ++i) {
        if (g_reportDirectory[i] == '/')
            g_reportDirectory[i] = '\\';
    }

    CreateDirectoryA(g_reportDirectory, nullptr);

    GetModuleFileNameA(nullptr, g_processPath, MAX_PATH);
    g_processPath[MAX_PATH - 1] = '\0';

    snapshotModules();

    g_stackOverflowReported.store(false, std::memory_order_release);

    const LPTOP_LEVEL_EXCEPTION_FILTER previous = SetUnhandledExceptionFilter(&unhandledFilter);
    if (previous != &unhandledFilter)
        g_previousFilter.store(previous, std::memory_order_release);

    g_vectoredHandle = AddVectoredExceptionHandler(1, &vectoredHandler);

    g_installed.store(true, std::memory_order_release);
    return true;
}

void CrashReporter::completeInstall() noexcept
{
    if (g_symbolsReady.load(std::memory_order_acquire))
        return;

    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME | SYMOPT_LOAD_LINES |
                  SYMOPT_FAIL_CRITICAL_ERRORS);
    if (SymInitialize(GetCurrentProcess(), nullptr, TRUE))
        g_symbolsReady.store(true, std::memory_order_release);

    snapshotModules();
}

void CrashReporter::uninstall() noexcept
{
    g_installed.store(false, std::memory_order_release);

    if (g_vectoredHandle) {
        RemoveVectoredExceptionHandler(g_vectoredHandle);
        g_vectoredHandle = nullptr;
    }

    const LPTOP_LEVEL_EXCEPTION_FILTER previous =
        g_previousFilter.load(std::memory_order_acquire);
    const LPTOP_LEVEL_EXCEPTION_FILTER current = SetUnhandledExceptionFilter(previous);
    if (current != nullptr && current != &unhandledFilter) {
        // Another handler was installed after ours; restore it to keep its chain intact.
        SetUnhandledExceptionFilter(current);
    } else {
        g_previousFilter.store(nullptr, std::memory_order_release);
    }

    if (g_symbolsReady.exchange(false, std::memory_order_acq_rel))
        SymCleanup(GetCurrentProcess());
}

void CrashReporter::setGameProfile(std::string_view id, std::string_view displayName,
                                   std::uint32_t timeDateStamp, std::uint32_t sizeOfImage,
                                   std::uint32_t checkSum) noexcept
{
    copyLabel(g_profileId, kLabelCapacity, id);
    copyLabel(g_profileName, kLabelCapacity, displayName);
    g_profileTimeDateStamp = timeDateStamp;
    g_profileSizeOfImage = sizeOfImage;
    g_profileCheckSum = checkSum;
    g_profileKnown.store(true, std::memory_order_release);
}

void CrashReporter::setActiveMod(std::string_view modId) noexcept
{
    if (ThreadSlot* slot = claimSlot())
        copyLabel(slot->activeMod, kLabelCapacity, modId);
}

void CrashReporter::setActiveHook(std::string_view hookLabel) noexcept
{
    if (ThreadSlot* slot = claimSlot())
        copyLabel(slot->activeHook, kLabelCapacity, hookLabel);
}

void CrashReporter::pushBreadcrumb(std::string_view text) noexcept
{
    g_breadcrumbs.push(GetCurrentThreadId(), text);
}

void CrashReporter::pushBreadcrumb(std::string_view text, std::string_view detail) noexcept
{
    g_breadcrumbs.push(GetCurrentThreadId(), text, detail);
}

void CrashReporter::declareThreadRole(ThreadRole role) noexcept
{
    ThreadSlot* slot = claimSlot();
    if (!slot)
        return;

    std::uint8_t unknown = static_cast<std::uint8_t>(ThreadRole::Unknown);
    slot->role.compare_exchange_strong(unknown, static_cast<std::uint8_t>(role),
                                       std::memory_order_acq_rel);
}

void CrashReporter::currentHook(char* out, std::size_t capacity) noexcept
{
    if (!out || capacity == 0)
        return;
    out[0] = '\0';

    const ThreadSlot* slot = findSlot(GetCurrentThreadId());
    if (!slot)
        return;

    std::size_t i = 0;
    for (; i < capacity - 1 && i < kLabelCapacity && slot->activeHook[i] != '\0'; ++i)
        out[i] = slot->activeHook[i];
    out[i] = '\0';
}

void CrashReporter::registerMod(std::string_view id, std::string_view version,
                                bool loaded) noexcept
{
    const std::size_t index = g_modCount.load(std::memory_order_acquire);
    if (index >= kMaxRegisteredMods)
        return;

    copyLabel(g_mods[index].id, kLabelCapacity, id);
    copyLabel(g_mods[index].version, kVersionCapacity, version);
    g_mods[index].loaded = loaded;
    g_modCount.store(index + 1, std::memory_order_release);
}

void CrashReporter::forgetMods() noexcept
{
    g_modCount.store(0, std::memory_order_release);
}

BreadcrumbRing& CrashReporter::breadcrumbs() noexcept
{
    return g_breadcrumbs;
}

std::size_t CrashReporter::reportsWritten() noexcept
{
    return g_reportsWritten.load(std::memory_order_acquire);
}

const char* CrashReporter::lastReportPath() noexcept
{
    return g_reportPath;
}

const char* CrashReporter::lastDumpPath() noexcept
{
    return g_dumpPath;
}

ScopedHook::ScopedHook(std::string_view label) noexcept
{
    CrashReporter::currentHook(_previous, sizeof(_previous));
    CrashReporter::setActiveHook(label);
}

ScopedHook::~ScopedHook()
{
    CrashReporter::setActiveHook(_previous);
}

ScopedMod::ScopedMod(std::string_view modId) noexcept
{
    CrashReporter::setActiveMod(modId);
}

ScopedMod::~ScopedMod()
{
    CrashReporter::setActiveMod("");
}

} // namespace crabe::infrastructure
