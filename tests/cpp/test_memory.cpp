/*
** CrabeLoader
** File description:
** Unit tests for crabe::memory::isReadable: null, zero size, overflow and multi-page spans.
** Covers PAGE_NOACCESS, PAGE_GUARD, uncommitted pages and copy-on-write mappings.
** Runs offline as an independent C++23 test binary with no game process or hooks.
**
** Authors: @LucasLhomme
*/

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <windows.h>

#include "infrastructure/hooking/memory.hpp"

namespace {

int g_checks = 0;

void require(bool condition, const std::string& message)
{
    ++g_checks;
    if (!condition) {
        std::cerr << "[FAILED] " << message << std::endl;
        std::exit(1);
    }
}

size_t systemPageSize()
{
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    return static_cast<size_t>(info.dwPageSize);
}

class VirtualPages final {
public:
    explicit VirtualPages(size_t size, DWORD allocationType = MEM_RESERVE | MEM_COMMIT,
                          DWORD protect = PAGE_READWRITE)
        : _base(VirtualAlloc(nullptr, size, allocationType, protect))
        , _size(size)
    {
    }

    ~VirtualPages()
    {
        if (_base) {
            VirtualFree(_base, 0, MEM_RELEASE);
        }
    }

    VirtualPages(const VirtualPages&) = delete;
    VirtualPages& operator=(const VirtualPages&) = delete;
    VirtualPages(VirtualPages&&) = delete;
    VirtualPages& operator=(VirtualPages&&) = delete;

    [[nodiscard]] void* data() const { return _base; }
    [[nodiscard]] uintptr_t address() const { return reinterpret_cast<uintptr_t>(_base); }
    [[nodiscard]] size_t size() const { return _size; }

private:
    void* _base = nullptr;
    size_t _size = 0;
};

class ScopedMapping final {
public:
    explicit ScopedMapping(size_t size, DWORD fileProtect, DWORD mapAccess)
        : _handle(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, fileProtect,
                                     0, static_cast<DWORD>(size), nullptr))
    {
        if (_handle) {
            _view = MapViewOfFile(_handle, mapAccess, 0, 0, size);
        }
    }

    ~ScopedMapping()
    {
        if (_view) {
            UnmapViewOfFile(_view);
        }
        if (_handle) {
            CloseHandle(_handle);
        }
    }

    ScopedMapping(const ScopedMapping&) = delete;
    ScopedMapping& operator=(const ScopedMapping&) = delete;
    ScopedMapping(ScopedMapping&&) = delete;
    ScopedMapping& operator=(ScopedMapping&&) = delete;

    [[nodiscard]] void* data() const { return _view; }
    [[nodiscard]] uintptr_t address() const { return reinterpret_cast<uintptr_t>(_view); }

private:
    HANDLE _handle = nullptr;
    void* _view = nullptr;
};

void testBasicAndEdgeCases()
{
    std::array<uint8_t, 64> buffer{};
    const auto base = reinterpret_cast<uintptr_t>(buffer.data());

    require(crabe::memory::isReadable(base, buffer.size()), "committed stack buffer is readable");
    require(crabe::memory::isReadable(base, 1), "single byte of readable buffer is readable");
    require(!crabe::memory::isReadable(0, 1), "null pointer is not readable");
    require(!crabe::memory::isReadable(0, 0), "null pointer with zero size is not readable");
    require(!crabe::memory::isReadable(base, 0), "zero size range is rejected");

    constexpr uintptr_t kMax = std::numeric_limits<uintptr_t>::max();
    require(!crabe::memory::isReadable(kMax, 2), "overflow at UINTPTR_MAX is rejected");
    require(!crabe::memory::isReadable(kMax - 3, 16), "wrapping range is rejected");
}

void testMultiPageProtectionBoundaries()
{
    const size_t pageSize = systemPageSize();
    VirtualPages pages(pageSize * 3);
    require(pages.data() != nullptr, "VirtualAlloc three committed pages succeeds");

    const uintptr_t base = pages.address();
    const uintptr_t secondPage = base + pageSize;
    require(crabe::memory::isReadable(base, pageSize * 3), "all three committed RW pages are readable");
    require(crabe::memory::isReadable(secondPage - 8, 16), "range spanning two RW pages is readable");

    DWORD oldProtect = 0;
    require(VirtualProtect(reinterpret_cast<LPVOID>(secondPage), pageSize, PAGE_NOACCESS, &oldProtect) != 0,
            "VirtualProtect second page to PAGE_NOACCESS succeeds");
    require(crabe::memory::isReadable(secondPage - 8, 8), "first page up to boundary remains readable");
    require(!crabe::memory::isReadable(secondPage - 8, 16), "range spanning into PAGE_NOACCESS is not readable");
    require(!crabe::memory::isReadable(secondPage, 4), "PAGE_NOACCESS page is not readable");
    require(!crabe::memory::isReadable(base, pageSize * 3), "range with interior PAGE_NOACCESS page is not readable");

    require(VirtualProtect(reinterpret_cast<LPVOID>(secondPage), pageSize,
                           PAGE_READWRITE | PAGE_GUARD, &oldProtect) != 0,
            "VirtualProtect second page to PAGE_GUARD succeeds");
    require(!crabe::memory::isReadable(secondPage - 8, 16), "range spanning into PAGE_GUARD is not readable");
    require(!crabe::memory::isReadable(secondPage, 4), "PAGE_GUARD page is not readable");

    require(VirtualProtect(reinterpret_cast<LPVOID>(secondPage), pageSize, PAGE_READWRITE, &oldProtect) != 0,
            "VirtualProtect restores second page to PAGE_READWRITE");
    require(crabe::memory::isReadable(base, pageSize * 3), "restored three-page span is readable again");
}

void testUncommittedSecondPage()
{
    const size_t pageSize = systemPageSize();
    VirtualPages reserved(pageSize * 2, MEM_RESERVE, PAGE_NOACCESS);
    require(reserved.data() != nullptr, "VirtualAlloc reserve two pages succeeds");

    void* committed = VirtualAlloc(reserved.data(), pageSize, MEM_COMMIT, PAGE_READWRITE);
    require(committed == reserved.data(), "committing first page succeeds");

    const uintptr_t base = reserved.address();
    require(crabe::memory::isReadable(base, pageSize), "committed first page is readable");
    require(!crabe::memory::isReadable(base + pageSize - 8, 16),
            "range spanning into reserved uncommitted page is not readable");
    require(!crabe::memory::isReadable(base + pageSize, 4), "reserved uncommitted page is not readable");
}

void testWriteCopyPages()
{
    const size_t pageSize = systemPageSize();
    ScopedMapping mapping(pageSize, PAGE_READWRITE, FILE_MAP_COPY);
    require(mapping.data() != nullptr, "FILE_MAP_COPY mapping succeeds");

    MEMORY_BASIC_INFORMATION mbi{};
    require(VirtualQuery(mapping.data(), &mbi, sizeof(mbi)) != 0, "VirtualQuery on FILE_MAP_COPY succeeds");
    require((mbi.Protect & PAGE_WRITECOPY) != 0, "FILE_MAP_COPY page has PAGE_WRITECOPY protection");
    require(crabe::memory::isReadable(mapping.address(), pageSize), "PAGE_WRITECOPY page is readable");

    VirtualPages execPages(pageSize);
    require(execPages.data() != nullptr, "VirtualAlloc page for protection check succeeds");
    DWORD oldProtect = 0;
    if (VirtualProtect(execPages.data(), pageSize, PAGE_WRITECOPY, &oldProtect) != 0) {
        require(crabe::memory::isReadable(execPages.address(), pageSize),
                "VirtualProtect PAGE_WRITECOPY page is readable");
    }
    if (VirtualProtect(execPages.data(), pageSize, PAGE_EXECUTE_WRITECOPY, &oldProtect) != 0) {
        require(crabe::memory::isReadable(execPages.address(), pageSize),
                "VirtualProtect PAGE_EXECUTE_WRITECOPY page is readable");
    }
}

} // namespace

int main()
{
    testBasicAndEdgeCases();
    testMultiPageProtectionBoundaries();
    testUncommittedSecondPage();
    testWriteCopyPages();

    std::cout << "[OK] test_memory: " << g_checks << " checks passed." << std::endl;
    return 0;
}
