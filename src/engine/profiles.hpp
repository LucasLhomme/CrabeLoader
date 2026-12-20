// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <cstddef>
namespace crabe::engine {
enum class GameVersion { unsupported, di1, di2, di3 };
struct Profile {
    GameVersion game;
    std::uint32_t timestamp, imageSize;
    const wchar_t* filename;
    bool backendIntegrated;
    bool archiveOverlay; // Native archive-qualified hooks, not ordinary asset overrides.
};
#ifdef CRABELOADER_ENABLE_DI2
inline constexpr bool di2Compiled = true;
#else
inline constexpr bool di2Compiled = false;
#endif
#ifdef CRABELOADER_ENABLE_DI3
inline constexpr bool di3Compiled = true;
#else
inline constexpr bool di3Compiled = false;
#endif
inline constexpr Profile profiles[] = {
    {GameVersion::di1, 0x58535B84, 0x1511000, L"DisneyInfinity1.exe", true, false},
    {GameVersion::di2, 0x58544921, 0x184D000, L"DisneyInfinity2.exe", di2Compiled, false},
    {GameVersion::di3, 0x5851C5D1, 0x209B000, L"DisneyInfinity3.exe", di3Compiled, false},
};
constexpr const Profile* identify(std::uint32_t timestamp, std::uint32_t size) noexcept {
    for (const auto& p : profiles) if (p.timestamp == timestamp && p.imageSize == size) return &p;
    return nullptr;
}
constexpr GameVersion identifyVersion(std::uint32_t timestamp, std::uint32_t size) noexcept {
    const auto* p = identify(timestamp, size);
    return p ? p->game : GameVersion::unsupported;
}
// Arithmetic only: callers must separately validate executable identity and instruction bytes.
constexpr std::uintptr_t resolveRva(std::uintptr_t base, std::uint32_t imageSize,
                                    std::uint32_t rva, std::size_t length = 1) noexcept {
    if (!base || !rva || !length || rva >= imageSize || length > imageSize-rva ||
        base > UINTPTR_MAX - rva || length-1 > UINTPTR_MAX-(base+rva)) return 0;
    return base+rva;
}
}
