/*
** CrabeLoader
** File description:
** Declares an optional detour breaking seek-starvation silence on non-Vorbis music streams.
** Suppresses CAkMusicPBI slot 13 only when called from the known post-buffer return site.
** Keeps no Win32 or hook headers here; memory patching lives in the matching .cpp file.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_INFRASTRUCTURE_PATCH_WWISE_MUSIC_HPP_
#define CRABELOADER_INFRASTRUCTURE_PATCH_WWISE_MUSIC_HPP_

#include <array>
#include <cstdint>
#include <span>

namespace crabe::infrastructure::patch {

inline constexpr std::array<std::uint8_t, 24> kMusicSeekPrologue = {
    0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x56, 0x8D,
    0x45, 0xF8, 0x50, 0x8D, 0x55, 0xFC, 0x8B, 0xF1,
    0x8B, 0x8E, 0x08, 0x02, 0x00, 0x00, 0x52, 0x56,
};

// Call/compare sequence spanning callerRva - 2 (`call edx; cmp eax, 1`).
inline constexpr std::array<std::uint8_t, 5> kMusicSeekCallerSite = {
    0xFF, 0xD2, 0x83, 0xF8, 0x01,
};

// Returns true when a seek invocation originated at the targeted music starvation return site.
[[nodiscard]] constexpr bool shouldSuppressMusicSeek(std::uintptr_t returnAddress,
                                                     std::uintptr_t moduleBase,
                                                     std::uint32_t callerRva) noexcept
{
    if (moduleBase == 0 || callerRva == 0 || returnAddress < moduleBase)
        return false;
    return (returnAddress - moduleBase) == static_cast<std::uintptr_t>(callerRva);
}

// Checks whether a byte span starts with the expected CAkMusicPBI slot 13 prologue.
[[nodiscard]] constexpr bool matchesMusicSeekPrologue(
    std::span<const std::uint8_t> bytes) noexcept
{
    if (bytes.size() < kMusicSeekPrologue.size())
        return false;
    for (std::size_t i = 0; i < kMusicSeekPrologue.size(); ++i) {
        if (bytes[i] != kMusicSeekPrologue[i])
            return false;
    }
    return true;
}

class PatchWwiseMusic final {
public:
    // Returns the singleton instance managing the Wwise music stream detour.
    [[nodiscard]] static PatchWwiseMusic& get() noexcept;

    // Installs the detour after verifying active profile RVAs and target instruction bytes.
    bool install();

    // Removes the detour if currently installed.
    void remove();

    // Returns true when the Wwise music stream detour is active.
    [[nodiscard]] bool isInstalled() const noexcept;

private:
    PatchWwiseMusic() = default;
};

} // namespace crabe::infrastructure::patch

#endif // CRABELOADER_INFRASTRUCTURE_PATCH_WWISE_MUSIC_HPP_
