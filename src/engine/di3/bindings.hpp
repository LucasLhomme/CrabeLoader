#pragma once
#include <cstdint>
namespace crabe::engine::di3 {
// Source-derived ABI; no native invocation enabled in Phase 2.
using LoadFn = void*(__cdecl*)(const char*, std::uint32_t*, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
using AllocateFn = void*(__cdecl*)(std::uint32_t);
}
