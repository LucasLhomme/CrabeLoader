/*
** CrabeLoader
** File description:
** Rewrites DXBC compute shader bone palettes from cb4[400] to cb4[1024] with valid checksums.
** Hooks ID3D11Device::CreateComputeShader via a temporary D3D11 dummy device vtable lookup.
** Guards every rewrite with SEH and falls back to the original bytecode if creation fails.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/patch/patch_bone_palette.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_set>

#include <d3d11.h>
#include <windows.h>

#include "infrastructure/diagnostics/crash_handler.hpp"
#include "infrastructure/hooking/hook.hpp"
#include "shared/logger.hpp"

namespace crabe::infrastructure::patch {

namespace {

using CreateComputeShaderFn = HRESULT(STDMETHODCALLTYPE*)(
    ID3D11Device* self,
    const void* shaderBytecode,
    SIZE_T bytecodeLength,
    ID3D11ClassLinkage* classLinkage,
    ID3D11ComputeShader** outComputeShader);

constexpr std::size_t kCreateComputeShaderVtableIndex = 18;
constexpr const char* kHookOwner = "CrabeLoader:BonePaletteFix";
constexpr const char* kHookName = "ID3D11Device::CreateComputeShader";
constexpr std::array<std::uint8_t, 4> kDxbcMagic = {'D', 'X', 'B', 'C'};

constexpr std::array<std::uint32_t, 64> kMd5Shifts = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
};

constexpr std::array<std::uint32_t, 64> kMd5Constants = {
    0xD76AA478u, 0xE8C7B756u, 0x242070DBu, 0xC1BDCEEEu,
    0xF57C0FAFu, 0x4787C62Au, 0xA8304613u, 0xFD469501u,
    0x698098D8u, 0x8B44F7AFu, 0xFFFF5BB1u, 0x895CD7BEu,
    0x6B901122u, 0xFD987193u, 0xA679438Eu, 0x49B40821u,
    0xF61E2562u, 0xC040B340u, 0x265E5A51u, 0xE9B6C7AAu,
    0xD62F105Du, 0x02441453u, 0xD8A1E681u, 0xE7D3FBC8u,
    0x21E1CDE6u, 0xC33707D6u, 0xF4D50D87u, 0x455A14EDu,
    0xA9E3E905u, 0xFCEFA3F8u, 0x676F02D9u, 0x8D2A4C8Au,
    0xFFFA3942u, 0x8771F681u, 0x6D9D6122u, 0xFDE5380Cu,
    0xA4BEEA44u, 0x4BDECFA9u, 0xF6BB4B60u, 0xBEBFBC70u,
    0x289B7EC6u, 0xEAA127FAu, 0xD4EF3085u, 0x04881D05u,
    0xD9D4D039u, 0xE6DB99E5u, 0x1FA27CF8u, 0xC4AC5665u,
    0xF4292244u, 0x432AFF97u, 0xAB9423A7u, 0xFC93A039u,
    0x655B59C3u, 0x8F0CCC92u, 0xFFEFF47Du, 0x85845DD1u,
    0x6FA87E4Fu, 0xFE2CE6E0u, 0xA3014314u, 0x4E0811A1u,
    0xF7537E82u, 0xBD3AF235u, 0x2AD7D2BBu, 0xEB86D391u,
};

struct ComDeleter final {
    void operator()(IUnknown* ptr) const noexcept
    {
        if (ptr)
            ptr->Release();
    }
};

std::mutex g_hookMutex;
Hook g_createComputeShaderHook;
std::atomic<bool> g_installed{false};

std::mutex g_logMutex;
std::unordered_set<std::uint32_t> g_loggedWidenedHashes;
std::unordered_set<std::uint32_t> g_loggedFailedHashes;

[[nodiscard]] constexpr std::uint32_t rotateLeft(std::uint32_t value,
                                                 std::uint32_t shift) noexcept
{
    return (value << shift) | (value >> (32u - shift));
}

[[nodiscard]] std::uint32_t readU32LE(const std::uint8_t* ptr) noexcept
{
    std::uint32_t value = 0;
    std::memcpy(&value, ptr, sizeof(value));
    return value;
}

void writeU32LE(std::uint8_t* ptr, std::uint32_t value) noexcept
{
    std::memcpy(ptr, &value, sizeof(value));
}

// Processes a single 64-byte block through the standard MD5 compression function.
void compressMd5Block(std::array<std::uint32_t, 4>& state,
                      const std::uint8_t block[64]) noexcept
{
    std::array<std::uint32_t, 16> words{};
    for (std::size_t i = 0; i < words.size(); ++i)
        words[i] = readU32LE(block + (i * 4));

    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];

    for (std::size_t i = 0; i < 64; ++i) {
        std::uint32_t f = 0;
        std::size_t g = 0;
        if (i < 16) {
            f = (b & c) | ((~b) & d);
            g = i;
        } else if (i < 32) {
            f = (d & b) | ((~d) & c);
            g = (5 * i + 1) % 16;
        } else if (i < 48) {
            f = b ^ c ^ d;
            g = (3 * i + 5) % 16;
        } else {
            f = c ^ (b | (~d));
            g = (7 * i) % 16;
        }
        const std::uint32_t temp = f + a + kMd5Constants[i] + words[g];
        a = d;
        d = c;
        c = b;
        b = b + rotateLeft(temp, kMd5Shifts[i]);
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

// Computes an FNV-1a 32-bit digest for shader log deduplication.
[[nodiscard]] std::uint32_t computeShaderLogHash(const std::uint8_t* data,
                                                 std::size_t length) noexcept
{
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = 0; i < length; ++i) {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

// Logs a widened shader once per unique hash.
void logWidenedOnce(std::uint32_t hash, std::size_t length)
{
    bool firstTime = false;
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        firstTime = g_loggedWidenedHashes.insert(hash).second;
    }
    if (firstTime) {
        shared::Logger::getInstance().info(
            "PatchBonePalette: widened compute shader 0x{:08X} ({} bytes) cb4[400] -> cb4[{}].",
            hash, length, kWidenedBonePaletteSize);
    }
}

// Logs a refused rewrite fallback once per unique hash.
void logFallbackOnce(std::uint32_t hash, HRESULT hr)
{
    bool firstTime = false;
    {
        std::lock_guard<std::mutex> lock(g_logMutex);
        firstTime = g_loggedFailedHashes.insert(hash).second;
    }
    if (firstTime) {
        shared::Logger::getInstance().warning(
            "PatchBonePalette: widened compute shader 0x{:08X} rejected (0x{:08X}); using original.",
            hash, static_cast<std::uint32_t>(hr));
    }
}

// Resolves ID3D11Device::CreateComputeShader from a temporary hidden D3D11 dummy device.
[[nodiscard]] void* resolveCreateComputeShader() noexcept
{
    constexpr std::array<D3D_DRIVER_TYPE, 2> kDriverTypes = {
        D3D_DRIVER_TYPE_HARDWARE,
        D3D_DRIVER_TYPE_WARP,
    };

    for (const D3D_DRIVER_TYPE driverType : kDriverTypes) {
        ID3D11Device* rawDevice = nullptr;
        ID3D11DeviceContext* rawContext = nullptr;
        const HRESULT hr = D3D11CreateDevice(
            nullptr, driverType, nullptr, 0,
            nullptr, 0, D3D11_SDK_VERSION,
            &rawDevice, nullptr, &rawContext);
        std::unique_ptr<ID3D11Device, ComDeleter> device(rawDevice);
        std::unique_ptr<ID3D11DeviceContext, ComDeleter> context(rawContext);
        if (SUCCEEDED(hr) && device) {
            void** vtable = *reinterpret_cast<void***>(device.get());
            if (vtable && vtable[kCreateComputeShaderVtableIndex])
                return vtable[kCreateComputeShaderVtableIndex];
        }
    }
    return nullptr;
}

// Safely attempts to widen a DXBC compute shader inside an SEH and C++ exception guard.
[[nodiscard]] bool tryWidenGuarded(const std::uint8_t* bytecode, std::size_t length,
                                   std::vector<std::uint8_t>& outWidened,
                                   std::uint32_t& outHash) noexcept
{
    bool widenedOk = false;
    const bool guardedOk = CrashHandler::runGuarded([&]() {
        try {
            outWidened = widenBonePaletteDxbc(bytecode, length);
            if (!outWidened.empty()) {
                outHash = computeShaderLogHash(bytecode, length);
                widenedOk = true;
            }
        } catch (...) {
            outWidened.clear();
            widenedOk = false;
        }
    }, "PatchBonePalette::widenBonePaletteDxbc");

    if (!guardedOk) {
        outWidened.clear();
        return false;
    }
    return widenedOk;
}

// Detour for ID3D11Device::CreateComputeShader (vtable slot 18).
HRESULT STDMETHODCALLTYPE hkCreateComputeShader(
    ID3D11Device* self,
    const void* shaderBytecode,
    SIZE_T bytecodeLength,
    ID3D11ClassLinkage* classLinkage,
    ID3D11ComputeShader** outComputeShader)
{
    auto orig = reinterpret_cast<CreateComputeShaderFn>(g_createComputeShaderHook.getOriginal());
    if (!orig)
        return E_FAIL;

    if (!shaderBytecode || bytecodeLength < kDxbcHeaderSize)
        return orig(self, shaderBytecode, bytecodeLength, classLinkage, outComputeShader);

    const auto* bytes = static_cast<const std::uint8_t*>(shaderBytecode);
    std::vector<std::uint8_t> widened;
    std::uint32_t shaderHash = 0;
    if (tryWidenGuarded(bytes, bytecodeLength, widened, shaderHash)) {
        const HRESULT hr = orig(self, widened.data(), widened.size(), classLinkage, outComputeShader);
        if (SUCCEEDED(hr)) {
            logWidenedOnce(shaderHash, bytecodeLength);
            return hr;
        }
        logFallbackOnce(shaderHash, hr);
    }

    return orig(self, shaderBytecode, bytecodeLength, classLinkage, outComputeShader);
}

} // namespace

// Computes the standard DXBC MD5-variant checksum over data[20..size).
void computeDxbcChecksum(const std::uint8_t* data, std::size_t size,
                         std::uint8_t out[kDxbcChecksumSize]) noexcept
{
    if (!out)
        return;
    if (!data || size < kDxbcHeaderSize) {
        std::memset(out, 0, kDxbcChecksumSize);
        return;
    }

    const std::uint8_t* message = data + kDxbcHeaderSize;
    const std::size_t messageLength = size - kDxbcHeaderSize;
    const std::uint32_t numBits = static_cast<std::uint32_t>(messageLength) * 8u;
    const std::uint32_t tailLength = (numBits >> 2u) | 1u;

    std::array<std::uint32_t, 4> state = {
        0x67452301u,
        0xEFCDAB89u,
        0x98BADCFEu,
        0x10325476u,
    };

    const std::size_t fullBlocks = messageLength & ~std::size_t{63};
    for (std::size_t offset = 0; offset < fullBlocks; offset += 64)
        compressMd5Block(state, message + offset);

    const std::size_t remainder = messageLength - fullBlocks;
    std::array<std::uint8_t, 64> block{};

    // DXBC's MD5 variant frames the final partial block with bit-length at word 0
    // and (bitLength >> 2) | 1 at word 15, spilling into an extra block at >= 56 bytes.
    if (remainder >= 56) {
        std::memcpy(block.data(), message + fullBlocks, remainder);
        block[remainder] = 0x80u;
        compressMd5Block(state, block.data());

        block.fill(0);
        writeU32LE(block.data(), numBits);
        writeU32LE(block.data() + 60, tailLength);
        compressMd5Block(state, block.data());
    } else {
        writeU32LE(block.data(), numBits);
        if (remainder > 0)
            std::memcpy(block.data() + 4, message + fullBlocks, remainder);
        block[4 + remainder] = 0x80u;
        writeU32LE(block.data() + 60, tailLength);
        compressMd5Block(state, block.data());
    }

    for (std::size_t i = 0; i < state.size(); ++i)
        writeU32LE(out + (i * 4), state[i]);
}

// Widens cb4[400] dynamic-indexed bone palette declarations to cb4[1024] in DXBC bytecode.
std::vector<std::uint8_t> widenBonePaletteDxbc(const std::uint8_t* bytecode, std::size_t length)
{
    if (!bytecode || length < kDxbcHeaderSize)
        return {};
    if (std::memcmp(bytecode, kDxbcMagic.data(), kDxbcMagic.size()) != 0)
        return {};

    constexpr std::size_t kPatternBytes = kBonePaletteDeclPattern.size() * sizeof(std::uint32_t);
    if (length < kDxbcHeaderSize + kPatternBytes)
        return {};

    std::vector<std::uint8_t> widened;
    for (std::size_t offset = kDxbcHeaderSize; offset + kPatternBytes <= length; offset += 4) {
        std::array<std::uint32_t, 4> candidate{};
        std::memcpy(candidate.data(), bytecode + offset, kPatternBytes);
        if (candidate != kBonePaletteDeclPattern)
            continue;

        if (widened.empty())
            widened.assign(bytecode, bytecode + length);
        writeU32LE(widened.data() + offset + (3 * sizeof(std::uint32_t)), kWidenedBonePaletteSize);
    }

    if (widened.empty())
        return {};

    std::array<std::uint8_t, kDxbcChecksumSize> checksum{};
    computeDxbcChecksum(widened.data(), widened.size(), checksum.data());
    std::memcpy(widened.data() + kDxbcChecksumOffset, checksum.data(), checksum.size());
    return widened;
}

// Returns the singleton instance managing the CreateComputeShader detour.
PatchBonePalette& PatchBonePalette::get() noexcept
{
    static PatchBonePalette instance;
    return instance;
}

// Installs the ID3D11Device::CreateComputeShader detour via a temporary dummy device.
bool PatchBonePalette::install()
{
    std::lock_guard<std::mutex> lock(g_hookMutex);
    if (g_installed.load(std::memory_order_relaxed))
        return true;

    shared::Logger& logger = shared::Logger::getInstance();
    void* target = resolveCreateComputeShader();
    if (!target) {
        logger.warning("PatchBonePalette: failed to resolve ID3D11Device::CreateComputeShader.");
        return false;
    }

    const auto installed = g_createComputeShaderHook.installChecked(
        kHookOwner,
        target,
        reinterpret_cast<void*>(&hkCreateComputeShader),
        kHookName);
    if (!installed) {
        logger.warning("PatchBonePalette: could not hook {} at 0x{:X}: {}.",
                       kHookName, reinterpret_cast<std::uintptr_t>(target),
                       describe(installed.error()));
        return false;
    }

    g_installed.store(true, std::memory_order_release);
    logger.info("PatchBonePalette: installed compute shader bone palette widening (100 -> 256 bones).");
    return true;
}

// Removes the detour if currently installed.
void PatchBonePalette::remove()
{
    std::lock_guard<std::mutex> lock(g_hookMutex);
    if (!g_installed.load(std::memory_order_relaxed))
        return;

    g_createComputeShaderHook.remove();
    g_installed.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> logLock(g_logMutex);
        g_loggedWidenedHashes.clear();
        g_loggedFailedHashes.clear();
    }
    shared::Logger::getInstance().info("PatchBonePalette: removed compute shader bone palette widening.");
}

// Returns true when the CreateComputeShader detour is active.
bool PatchBonePalette::isInstalled() const noexcept
{
    return g_installed.load(std::memory_order_acquire);
}

} // namespace crabe::infrastructure::patch
