// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <cstddef>
namespace crabe::engine::di1 {
    constexpr std::uint32_t loadRva = 0x1E200, loadAndAllocRva = 0x1E5F0;
    constexpr std::uint32_t signalRva = 0x1D5F0, allocateRva = 0xA3B0;
    // Status fields written on completion: data pointer, byte count and error code.
    constexpr std::size_t statusData = 0x18, statusBytes = 0x14, statusError = 0x10;


    using LoadFn = bool(__cdecl*)(const char*, void*, unsigned, unsigned, void*);
    using LoadAndAllocFn = bool(__cdecl*)(const char*, void**, unsigned, bool, void*, void*);
    using SignalFn = void(__thiscall*)(void*);
    using AllocateFn = void*(__cdecl*)(unsigned, bool, unsigned*, void*);
}
