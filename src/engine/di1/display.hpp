// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
namespace crabe::engine::di1 {
    constexpr std::uint32_t supportedRva = 0x98EC0;
    constexpr std::uint32_t containsRva = 0x24C60;
    constexpr std::uint32_t viewportRva = 0x3C5440;
    constexpr std::uint32_t targetRva = 0x9D890;
    constexpr std::uint32_t fovRva = 0xA59C0;
    constexpr std::uint32_t aspectRva = 0xA5A10;
    constexpr std::uint32_t applyProjectionRva = 0xD7FA70;
    constexpr std::uint32_t keyboardFlagsRva = 0x98369;
    constexpr std::uint32_t inputDriverRva = 0x121D060;
    constexpr std::uint32_t inputDriverVtableRva = 0xE9BAD4;
}
