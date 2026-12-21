/*
** CrabeLoader
** File description:
** Implements PEB module snapshotting, register formatting, symbol lookup, and stack walking.
** Uses only static buffers and SEH-guarded reads so fault-time diagnostics allocate nothing.
** Targets Win32 (x86) explicitly; exception handlers and report assembly stay in crash_reporter.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/diagnostics/crash_stackwalk.hpp"

#include <atomic>
#include <cstddef>
#include <cstring>
#include <limits>

#include <dbghelp.h>
#include <intrin.h>

#include "infrastructure/diagnostics/crash_reporter.hpp"

#if !defined(_M_IX86)
#error "crash_stackwalk.cpp targets Win32 (x86): CrabeLoader ships as a 32-bit proxy DLL, \
the register dump names EAX/EIP/EBP and the PEB is read from fs:[0x30]."
#endif

#if defined(_MSC_VER)
#pragma comment(lib, "dbghelp.lib")
#endif

namespace crabe::infrastructure::crash {

namespace {

    constexpr std::size_t kMaxFrames = 64;
    constexpr std::size_t kMinWalkFramesBeforeScan = 4;
    constexpr std::size_t kMaxRawScanFrames = 32;
    constexpr std::size_t kMaxStackScanBytes = 64u * 1024u;
    constexpr std::uintptr_t kMinUserAddress = 0x10000u;
    constexpr std::size_t kSymbolNameCapacity = 384;
    constexpr DWORD kReadableProtectMask =
        PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
        PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    constexpr DWORD kExecutableProtectMask =
        PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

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

    ModuleEntry g_modules[kMaxModules];
    std::atomic<std::size_t> g_moduleCount{0};

    CONTEXT g_walkContext{};
    STACKFRAME64 g_walkFrame{};
    std::uintptr_t g_seenFrames[kMaxFrames]{};
    alignas(8) char g_symbolStorage[sizeof(SYMBOL_INFO) + kSymbolNameCapacity]{};
    IMAGEHLP_LINE64 g_lineInfo{};

    void narrowUnicodeName(char* destination,
                           std::size_t capacity,
                           const UnicodeStringLite& source) noexcept
    {
        destination[0] = '\0';
        if (!source.buffer || source.length == 0)
            return;

        std::size_t count = source.length / sizeof(wchar_t);
        if (count > capacity - 1)
            count = capacity - 1;

        destination[count] = '\0';
        for (std::size_t index = 0; index < count; ++index) {
            const wchar_t wide = source.buffer[index];
            destination[index] = (wide > 0 && wide < 0x80) ? static_cast<char>(wide) : '?';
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
            narrowUnicodeName(module.name, kModuleNameCapacity, entry->baseDllName);
            ++count;
        }

        g_moduleCount.store(count, std::memory_order_release);
    }

    void writeSymbol(FileSink& sink, HANDLE process, std::uintptr_t address,
                     bool symbolsReady) noexcept
    {
        if (!symbolsReady)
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

    [[nodiscard]] bool isPageReadable(const MEMORY_BASIC_INFORMATION& memoryInfo) noexcept
    {
        return memoryInfo.State == MEM_COMMIT &&
               (memoryInfo.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0 &&
               (memoryInfo.Protect & kReadableProtectMask) != 0;
    }

    [[nodiscard]] bool isPageExecutable(const MEMORY_BASIC_INFORMATION& memoryInfo) noexcept
    {
        return memoryInfo.State == MEM_COMMIT &&
               (memoryInfo.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0 &&
               (memoryInfo.Protect & kExecutableProtectMask) != 0;
    }

    [[nodiscard]] bool tryReadPointer(std::uintptr_t address, std::uintptr_t& outValue) noexcept
    {
        __try {
            outValue = *reinterpret_cast<const std::uintptr_t*>(address);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    [[nodiscard]] bool tryReadBytes(std::uintptr_t address, std::uint8_t* outBytes,
                                    std::size_t length) noexcept
    {
        __try {
            std::memcpy(outBytes, reinterpret_cast<const void*>(address), length);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    }

    [[nodiscard]] bool containsFrame(std::size_t count, std::uintptr_t address) noexcept
    {
        for (std::size_t index = 0; index < count; ++index) {
            if (g_seenFrames[index] == address)
                return true;
        }
        return false;
    }

    [[nodiscard]] bool isAddressExecutable(std::uintptr_t address,
                                           std::uintptr_t& cachedStart,
                                           std::uintptr_t& cachedEnd) noexcept
    {
        if (address >= cachedStart && address < cachedEnd)
            return true;

        MEMORY_BASIC_INFORMATION memoryInfo{};
        if (VirtualQuery(reinterpret_cast<const void*>(address), &memoryInfo,
                         sizeof(memoryInfo)) == 0) {
            return false;
        }
        if (!isPageExecutable(memoryInfo))
            return false;

        cachedStart = reinterpret_cast<std::uintptr_t>(memoryInfo.BaseAddress);
        cachedEnd = cachedStart + memoryInfo.RegionSize;
        return address >= cachedStart && address < cachedEnd;
    }

    void writeRawStackScan(FileSink& sink, HANDLE process, const CONTEXT& context,
                           std::size_t walkedCount, bool symbolsReady) noexcept
    {
        std::uintptr_t cursor = context.Esp;
        const std::uintptr_t alignMask = alignof(std::uintptr_t) - 1;
        if ((cursor & alignMask) != 0)
            cursor = (cursor + alignMask) & ~alignMask;

        const std::uintptr_t maxAddress = std::numeric_limits<std::uintptr_t>::max();
        const std::uintptr_t scanEnd = (maxAddress - cursor < kMaxStackScanBytes)
                                           ? maxAddress
                                           : (cursor + kMaxStackScanBytes);

        std::size_t seenCount = walkedCount;
        std::size_t rawFound = 0;
        std::uintptr_t execStart = 0;
        std::uintptr_t execEnd = 0;

        while (cursor < scanEnd && rawFound < kMaxRawScanFrames && seenCount < kMaxFrames) {
            MEMORY_BASIC_INFORMATION memoryInfo{};
            if (VirtualQuery(reinterpret_cast<const void*>(cursor), &memoryInfo,
                             sizeof(memoryInfo)) == 0) {
                break;
            }
            if (!isPageReadable(memoryInfo))
                break;

            const auto regionBase = reinterpret_cast<std::uintptr_t>(memoryInfo.BaseAddress);
            std::uintptr_t regionEnd = regionBase + memoryInfo.RegionSize;
            if (regionEnd < regionBase || regionEnd > scanEnd)
                regionEnd = scanEnd;

            for (; cursor + sizeof(std::uintptr_t) <= regionEnd &&
                   rawFound < kMaxRawScanFrames && seenCount < kMaxFrames;
                 cursor += sizeof(std::uintptr_t)) {
                std::uintptr_t candidate = 0;
                if (!tryReadPointer(cursor, candidate))
                    break;
                if (candidate < kMinUserAddress || containsFrame(seenCount, candidate))
                    continue;

                const ModuleEntry* module = findModule(candidate);
                if (!module)
                    continue;

                const std::uintptr_t offset = candidate - module->base;
                if (offset < 2)
                    continue;

                const std::size_t available = offset < kMaxCallSiteBytes
                                                  ? static_cast<std::size_t>(offset)
                                                  : kMaxCallSiteBytes;
                if (!isAddressExecutable(candidate - 1, execStart, execEnd))
                    continue;

                const std::uintptr_t siteStart = candidate - available;
                if (siteStart < execStart && !isAddressExecutable(siteStart, execStart, execEnd))
                    continue;

                std::uint8_t callBytes[kMaxCallSiteBytes]{};
                if (!tryReadBytes(siteStart, callBytes, available))
                    continue;
                if (!isPrecededByCallInstruction(callBytes, available))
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
                writeSymbol(sink, process, candidate, symbolsReady);
                sink.line();
                ++rawFound;
            }
        }
    }

} // namespace

void snapshotModules() noexcept
{
    __try {
        snapshotModulesUnguarded();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

std::size_t moduleCount() noexcept
{
    return g_moduleCount.load(std::memory_order_acquire);
}

const ModuleEntry* moduleAt(std::size_t index) noexcept
{
    if (index >= moduleCount())
        return nullptr;
    return &g_modules[index];
}

const ModuleEntry* findModule(std::uintptr_t address) noexcept
{
    const std::size_t count = moduleCount();
    for (std::size_t index = 0; index < count; ++index) {
        const ModuleEntry& module = g_modules[index];
        if (address >= module.base && address < module.base + module.size)
            return &module;
    }
    return nullptr;
}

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

void writeModules(FileSink& sink) noexcept
{
    const std::size_t count = moduleCount();
    for (std::size_t index = 0; index < count; ++index) {
        const ModuleEntry& module = g_modules[index];
        sink.text("  ");
        sink.hex(static_cast<std::uint32_t>(module.base), 8);
        sink.text(" size 0x");
        sink.hex(module.size, 8);
        sink.text("  ");
        sink.text(module.name);
        sink.line();
    }
    if (count == 0) {
        sink.text("  (the module list could not be read)");
        sink.line();
    }
}

void writeRegisters(FileSink& sink, const CONTEXT& context) noexcept
{
    const auto writePair = [&](const char* name, DWORD value) noexcept {
        sink.text(name);
        sink.put('=');
        sink.hex(value, 8);
    };
    const auto writeSegment = [&](const char* name, DWORD value) noexcept {
        sink.text(name);
        sink.put('=');
        sink.hex(value, 4);
    };

    sink.text("  ");
    writePair("EAX", context.Eax); sink.put(' ');
    writePair("EBX", context.Ebx); sink.put(' ');
    writePair("ECX", context.Ecx); sink.put(' ');
    writePair("EDX", context.Edx);
    sink.line();

    sink.text("  ");
    writePair("ESI", context.Esi); sink.put(' ');
    writePair("EDI", context.Edi); sink.put(' ');
    writePair("EBP", context.Ebp); sink.put(' ');
    writePair("ESP", context.Esp);
    sink.line();

    sink.text("  ");
    writePair("EIP", context.Eip); sink.put(' ');
    writePair("EFL", context.EFlags);
    sink.line();

    sink.text("  ");
    writeSegment("CS", context.SegCs); sink.put(' ');
    writeSegment("SS", context.SegSs); sink.put(' ');
    writeSegment("DS", context.SegDs); sink.put(' ');
    writeSegment("ES", context.SegEs); sink.put(' ');
    writeSegment("FS", context.SegFs); sink.put(' ');
    writeSegment("GS", context.SegGs);
    sink.line();
}

void writeStack(FileSink& sink, const CONTEXT& context, bool symbolsReady) noexcept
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
                         SymGetModuleBase64, nullptr)) {
            break;
        }

        const auto programCounter = static_cast<std::uintptr_t>(g_walkFrame.AddrPC.Offset);
        if (programCounter == 0)
            break;

        g_seenFrames[walkedCount++] = programCounter;

        sink.text("  #");
        sink.dec(static_cast<std::uint32_t>(depth), 2);
        sink.put(' ');
        writeAddress(sink, programCounter);
        writeSymbol(sink, process, programCounter, symbolsReady);
        sink.line();
    }

    if (walkedCount < kMinWalkFramesBeforeScan)
        writeRawStackScan(sink, process, context, walkedCount, symbolsReady);
}

} // namespace crabe::infrastructure::crash
