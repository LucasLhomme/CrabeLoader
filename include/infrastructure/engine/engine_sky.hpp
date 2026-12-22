/*
** CrabeLoader
** File description:
** Declares the bridge to RealmManager_LoadSkyDomeInZone, the Script VM native that swaps a
** world's sky and lighting for a realm from realms/. No shipped script calls it.
** Knows no gameplay: it loads the realm it is given, Lua decides which and when.
**
** Authors: @LucasLhomme
*/

#ifndef ENGINE_SKY_HPP_
#define ENGINE_SKY_HPP_

#include <cstdint>
#include <optional>
#include <string>

namespace crabe::infrastructure {

class EngineSky final {
public:
    static EngineSky& get();

    // Clears loaded skies and loads the specified sky realm dome. Script thread only.
    [[nodiscard]] bool loadSkyDome(const std::string& realmName);

    // Returns the CRC of a sky realm name via RealmManager::GetRealmCrc, or nullopt if unavailable.
    [[nodiscard]] std::optional<std::uint32_t> getRealmCrc(const std::string& realmName);

    // Sets the blend weight (0..clampMax) of a sky realm across all viewports.
    [[nodiscard]] bool setBlendAmount(std::uint32_t realmCrc, float amount, float clampMax = 1.0f);

private:
    EngineSky() = default;

    void resolveOnce();

    bool _attempted{false};
    std::uintptr_t _handler{0};
    std::uintptr_t _realmMgrGlobal{0};
    std::uintptr_t _getRealmCrc{0};
    std::uintptr_t _setBlendAmountAll{0};
};

} // namespace crabe::infrastructure

#endif
