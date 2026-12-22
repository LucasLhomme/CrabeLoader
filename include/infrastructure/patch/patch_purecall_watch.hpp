/*
** CrabeLoader
** File description:
** Declares an optional diagnostic watcher around CRT _purecall (R6025) for crash triage.
** Exposes pure prologue verification and frame formatting helpers usable offline in tests.
** Keeps no Win32 or hook headers here; detour installation lives in the matching .cpp file.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_INFRASTRUCTURE_PATCH_PURECALL_WATCH_HPP_
#define CRABELOADER_INFRASTRUCTURE_PATCH_PURECALL_WATCH_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string>

namespace crabe::infrastructure::patch {

inline constexpr std::size_t kPureCallMaxFrames = 16u;
inline constexpr std::size_t kPureCallMaxLoggedCalls = 20u;

// Preferred-base-relative addresses referenced by the two ASLR-relocated operands in _purecall.
inline constexpr std::uint32_t kPureCallHandlerPtrRva = 0x01E29EB4u;
inline constexpr std::uint32_t kPureCallDecodePointerIatRva = 0x016E3140u;

// Verified CRT _purecall entry bytes from the supported PE image (preferred base 0x00400000):
//   push dword ptr [moduleBase + 0x01E29EB4]
//   call dword ptr [moduleBase + 0x016E3140]  ; DecodePointer
//   test eax, eax; je +2; call eax
//   push 0x19; call rel32                     ; _RT_PUREVIRT (R6025)
inline constexpr std::array<std::uint8_t, 25> kPureCallPrologue = {
    0xFF, 0x35, 0xB4, 0x9E, 0x22, 0x02,
    0xFF, 0x15, 0x40, 0x31, 0xAE, 0x01,
    0x85, 0xC0,
    0x74, 0x02,
    0xFF, 0xD0,
    0x6A, 0x19,
    0xE8, 0xDE, 0xE2, 0x00, 0x00,
};

// Mask ignoring the two 32-bit absolute operands relocated by ASLR (offsets 2..5 and 8..11).
inline constexpr std::array<std::uint8_t, 25> kPureCallPrologueMask = {
    0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF,
    0xFF, 0xFF,
    0xFF, 0xFF,
    0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

// Reads a 32-bit little-endian integer from a validated byte span at the given offset.
[[nodiscard]] constexpr std::uint32_t readLeU32(
    std::span<const std::uint8_t> bytes, std::size_t offset) noexcept
{
    return static_cast<std::uint32_t>(bytes[offset])
         | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8)
         | (static_cast<std::uint32_t>(bytes[offset + 2]) << 16)
         | (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

// Checks whether a byte span matches the verified CRT _purecall prologue.
// When moduleBase is non-zero, also validates both ASLR-relocated absolute operands.
[[nodiscard]] constexpr bool matchesPureCallPrologue(
    std::span<const std::uint8_t> bytes,
    std::uintptr_t moduleBase = 0) noexcept
{
    if (bytes.size() < kPureCallPrologue.size())
        return false;
    for (std::size_t i = 0; i < kPureCallPrologue.size(); ++i) {
        if ((bytes[i] & kPureCallPrologueMask[i])
            != (kPureCallPrologue[i] & kPureCallPrologueMask[i])) {
            return false;
        }
    }
    if (moduleBase != 0) {
        const auto expectedHandlerPtr =
            static_cast<std::uint32_t>(moduleBase + kPureCallHandlerPtrRva);
        const auto expectedDecodeIat =
            static_cast<std::uint32_t>(moduleBase + kPureCallDecodePointerIatRva);
        if (readLeU32(bytes, 2) != expectedHandlerPtr)
            return false;
        if (readLeU32(bytes, 8) != expectedDecodeIat)
            return false;
    }
    return true;
}

// Formats a captured instruction address relative to the main module when inside its image bounds.
[[nodiscard]] inline std::string formatPureCallFrame(std::uintptr_t addr,
                                                     std::uintptr_t moduleBase,
                                                     std::size_t moduleSize)
{
    if (moduleBase != 0 && moduleSize != 0 && addr >= moduleBase
        && (addr - moduleBase) < moduleSize) {
        return std::format("module+0x{:X}", addr - moduleBase);
    }
    return std::format("0x{:08X}", addr);
}

class PatchPureCallWatch final {
public:
    // Returns the singleton instance managing the CRT _purecall diagnostic watcher.
    [[nodiscard]] static PatchPureCallWatch& get() noexcept;

    // Installs the watcher after verifying the active profile RVA and prologue bytes.
    bool install();

    // Removes the watcher if currently installed.
    void remove();

    // Returns true when the CRT _purecall diagnostic watcher is active.
    [[nodiscard]] bool isInstalled() const noexcept;

private:
    PatchPureCallWatch() = default;
};

} // namespace crabe::infrastructure::patch

#endif // CRABELOADER_INFRASTRUCTURE_PATCH_PURECALL_WATCH_HPP_
