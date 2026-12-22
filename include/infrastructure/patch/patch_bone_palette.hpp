/*
** CrabeLoader
** File description:
** Declares optional D3D11 compute shader bone-palette widening (100 to 256 bones) for DXBC.
** Exposes pure DXBC checksum and bytecode rewrite helpers with no Win32 or D3D11 headers.
** Defers CreateComputeShader hooking and SEH fallback logic to the matching source file.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_INFRASTRUCTURE_PATCH_BONE_PALETTE_HPP_
#define CRABELOADER_INFRASTRUCTURE_PATCH_BONE_PALETTE_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace crabe::infrastructure::patch {

inline constexpr std::size_t kDxbcChecksumOffset = 4;
inline constexpr std::size_t kDxbcChecksumSize = 16;
inline constexpr std::size_t kDxbcHeaderSize = 20;

// Opcode sequence for `dcl_constantbuffer cb4[400], dynamicIndexed` (100 4x4 bone matrices).
inline constexpr std::array<std::uint32_t, 4> kBonePaletteDeclPattern = {
    0x04000859u,
    0x00208E46u,
    4u,
    400u,
};

// Widened constant buffer register count covering 256 4x4 bone matrices.
inline constexpr std::uint32_t kWidenedBonePaletteSize = 1024u;

// Computes the standard DXBC MD5-variant checksum over data[20..size).
void computeDxbcChecksum(const std::uint8_t* data, std::size_t size,
                         std::uint8_t out[kDxbcChecksumSize]) noexcept;

// Widens cb4[400] dynamic-indexed bone palette declarations to cb4[1024] in DXBC bytecode.
// Returns an empty vector when bytecode is not DXBC or the target pattern is absent.
[[nodiscard]] std::vector<std::uint8_t> widenBonePaletteDxbc(const std::uint8_t* bytecode,
                                                             std::size_t length);

class PatchBonePalette final {
public:
    // Returns the singleton instance managing the CreateComputeShader detour.
    [[nodiscard]] static PatchBonePalette& get() noexcept;

    // Installs the ID3D11Device::CreateComputeShader detour via a temporary dummy device.
    bool install();

    // Removes the detour if currently installed.
    void remove();

    // Returns true when the CreateComputeShader detour is active.
    [[nodiscard]] bool isInstalled() const noexcept;

private:
    PatchBonePalette() = default;
};

} // namespace crabe::infrastructure::patch

#endif // CRABELOADER_INFRASTRUCTURE_PATCH_BONE_PALETTE_HPP_
