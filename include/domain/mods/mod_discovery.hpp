/*
** CrabeLoader
** File description:
** Shared mod folder scanning, id assignment, and dependency-resolution preparation.
** Keeps ModManager and crabe-cli resolve in strict agreement on discovery rules.
** Pure C++23 with zero Win32 or logging dependencies.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_DOMAIN_MOD_DISCOVERY_HPP_
#define CRABELOADER_DOMAIN_MOD_DISCOVERY_HPP_

#include "domain/mods/dependency_resolver.hpp"
#include "domain/mods/mod_id.hpp"
#include "domain/mods/mod_manifest.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace crabe::domain {

    struct DiscoveredMod {
        std::string name;
        std::string id;
        std::filesystem::path path;
        bool isDirectory{false};
        ModManifest manifest;
    };

    // Scans modsFolder for mod subdirectories (ignoring '.'/'_' prefixes) and top-level .lua scripts.
    [[nodiscard]] std::vector<DiscoveredMod> scanModsDirectory(const std::filesystem::path& modsFolder);

    // Assigns deterministic unique ids to discovered mods, optionally recording collision renumberings.
    void assignDiscoveredModIds(std::vector<DiscoveredMod>& discoveredMods,
                                std::vector<ModIdRenumbering>* collisionRecords = nullptr);

    // Resolves dependency order for discoveredMods against loaderVersion.
    [[nodiscard]] ResolutionResult resolveDiscoveredMods(const std::vector<DiscoveredMod>& discoveredMods,
                                                         const SemVer& loaderVersion);

} // namespace crabe::domain

#endif // CRABELOADER_DOMAIN_MOD_DISCOVERY_HPP_
