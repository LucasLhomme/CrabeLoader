/*
** CrabeLoader
** File description:
** Declares a reusable RAII helper owning a single profile-verified inline RVA detour.
** Centralizes active-profile lookup, module base resolution, atomic state, and logging.
** Validates nothing game-specific itself; callers supply their own byte-verification functor.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_INFRASTRUCTURE_PATCH_RVA_DETOUR_HPP_
#define CRABELOADER_INFRASTRUCTURE_PATCH_RVA_DETOUR_HPP_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "domain/game_profile.hpp"
#include "infrastructure/engine/engine_profile_check.hpp"
#include "infrastructure/hooking/hook.hpp"
#include "shared/logger.hpp"

namespace crabe::infrastructure::patch {

// Owns an inline detour installed at a measured RVA inside the main executable image.
// Composed by patch modules to share lifecycle state, atomic metadata, and error logging.
class RvaDetour final {
public:
    RvaDetour() = default;
    ~RvaDetour() = default;

    RvaDetour(const RvaDetour&) = delete;
    RvaDetour& operator=(const RvaDetour&) = delete;
    RvaDetour(RvaDetour&&) = delete;
    RvaDetour& operator=(RvaDetour&&) = delete;

    // Resolves the main module, verifies the target bytes with verifyTarget, and installs detour.
    // Returns false without patching if the profile lacks the RVA, verification fails, or hooking fails.
    template <typename Verifier>
    [[nodiscard]] bool install(std::string_view componentName,
                               const char* hookOwner,
                               const char* hookName,
                               std::uint32_t targetRva,
                               void* detourFunction,
                               std::string_view skipReason,
                               Verifier&& verifyTarget)
    {
        if (_isInstalled.load(std::memory_order_relaxed))
            return true;

        shared::Logger& logger = shared::Logger::getInstance();
        const domain::GameProfile* activeGameProfile = domain::activeProfile();
        if (!activeGameProfile || targetRva == domain::kUnmeasured) {
            logger.info("{}: {}; skipping.", componentName, skipReason);
            return false;
        }

        const std::uintptr_t baseAddress = engine::mainModuleBase();
        if (baseAddress == 0) {
            logger.warning("{}: failed to resolve main module handle.", componentName);
            return false;
        }

        std::size_t imageSize = domain::runningGameIdentity().sizeOfImage;
        if (imageSize == 0)
            imageSize = activeGameProfile->sizeOfImage;

        const std::uintptr_t targetAddress = baseAddress + targetRva;
        if (!verifyTarget(targetAddress, baseAddress))
            return false;

        _moduleBase.store(baseAddress, std::memory_order_release);
        _moduleSize.store(imageSize, std::memory_order_release);

        const auto hookResult = _hook.installChecked(
            hookOwner,
            reinterpret_cast<void*>(targetAddress),
            detourFunction,
            hookName);
        if (!hookResult) {
            _moduleBase.store(0, std::memory_order_release);
            _moduleSize.store(0, std::memory_order_release);
            logger.warning("{}: could not hook {} at rva 0x{:X}: {}.",
                           componentName, hookName, targetRva, describe(hookResult.error()));
            return false;
        }

        _isInstalled.store(true, std::memory_order_release);
        return true;
    }

    // Removes the detour if installed and clears cached module bounds.
    // Returns true when an active detour was removed.
    bool remove()
    {
        if (!_isInstalled.load(std::memory_order_relaxed))
            return false;

        _hook.remove();
        _moduleBase.store(0, std::memory_order_release);
        _moduleSize.store(0, std::memory_order_release);
        _isInstalled.store(false, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool isInstalled() const noexcept
    {
        return _isInstalled.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::uintptr_t moduleBase() const noexcept
    {
        return _moduleBase.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::size_t moduleSize() const noexcept
    {
        return _moduleSize.load(std::memory_order_acquire);
    }

    template <typename FunctionPtr>
    [[nodiscard]] FunctionPtr originalAs() const noexcept
    {
        return reinterpret_cast<FunctionPtr>(_hook.getOriginal());
    }

private:
    Hook _hook;
    std::atomic<bool> _isInstalled{false};
    std::atomic<std::uintptr_t> _moduleBase{0};
    std::atomic<std::size_t> _moduleSize{0};
};

} // namespace crabe::infrastructure::patch

#endif // CRABELOADER_INFRASTRUCTURE_PATCH_RVA_DETOUR_HPP_
