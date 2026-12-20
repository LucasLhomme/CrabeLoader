#pragma once
#include <cstdint>
namespace crabe::engine::di2 {
// Source-derived ABI; used by the opt-in DI2 backend.
using LoadFn = void*(__cdecl*)(const char*, std::uint32_t*, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
using AllocateFn = void*(__cdecl*)(std::uint32_t);
}
