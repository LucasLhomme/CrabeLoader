/*
** CrabeLoader
** File description:
** Shared helpers for resolving the main executable base and verifying engine symbol RVAs.
** Keeps profile matching semantics explicit across engine resolver translation units.
** Header-only to avoid adding extra linkage requirements for small infrastructure modules.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_INFRASTRUCTURE_ENGINE_PROFILE_CHECK_HPP_
#define CRABELOADER_INFRASTRUCTURE_ENGINE_PROFILE_CHECK_HPP_

#include <windows.h>

#include <cstdint>

#include "domain/game_profile.hpp"

namespace crabe::infrastructure::engine {

// Returns the base address of the main executable module, or 0 if unavailable.
[[nodiscard]] inline std::uintptr_t mainModuleBase() noexcept
{
    const HMODULE mainModule = GetModuleHandleW(nullptr);
    return reinterpret_cast<std::uintptr_t>(mainModule);
}

// Verifies whether a resolved address matches the active profile RVA for symbolName.
// Returns true when no profile is active, or when allowUnmeasured is true and the RVA is unmeasured.
[[nodiscard]] inline bool symbolMatchesProfile(const domain::GameProfile* profile,
                                               std::uintptr_t moduleBase,
                                               const char* symbolName,
                                               std::uintptr_t resolvedAddress,
                                               bool allowUnmeasured = false) noexcept
{
    if (!profile)
        return true;
    const std::uint32_t expectedRva = profile->engineSymbolRva(symbolName);
    if (expectedRva == domain::kUnmeasured)
        return allowUnmeasured;
    return (moduleBase + expectedRva) == resolvedAddress;
}

} // namespace crabe::infrastructure::engine

#endif // CRABELOADER_INFRASTRUCTURE_ENGINE_PROFILE_CHECK_HPP_
