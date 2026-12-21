/*
** CrabeLoader
** File description:
** Implements shared mod directory scanning, id assignment, and resolution helpers.
** Both ModManager and crabe-cli call these functions so discovery rules never drift.
** Contains no Win32, Direct3D, or logging dependencies.
**
** Authors: @LucasLhomme
*/

#include "domain/mods/mod_discovery.hpp"

#include <system_error>
#include <utility>

namespace crabe::domain {

    // Scans modsFolder for mod subdirectories (ignoring '.'/'_' prefixes) and top-level .lua scripts.
    std::vector<DiscoveredMod> scanModsDirectory(const std::filesystem::path& modsFolder)
    {
        std::vector<DiscoveredMod> discoveredMods;
        std::error_code errorCode;

        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(modsFolder, errorCode)) {
            if (errorCode)
                break;
            if (entry.is_directory()) {
                std::string folderName = entry.path().filename().string();
                if (folderName.empty() || folderName[0] == '.' || folderName[0] == '_')
                    continue;
                DiscoveredMod candidate;
                candidate.name = std::move(folderName);
                candidate.path = entry.path();
                candidate.isDirectory = true;
                candidate.manifest = ModManifest(entry.path() / "mod.json");
                discoveredMods.push_back(std::move(candidate));
            } else if (entry.is_regular_file() && entry.path().extension() == ".lua") {
                DiscoveredMod candidate;
                candidate.name = entry.path().stem().string();
                candidate.path = entry.path();
                candidate.isDirectory = false;
                discoveredMods.push_back(std::move(candidate));
            }
        }

        return discoveredMods;
    }

    // Assigns deterministic unique ids to discovered mods, optionally recording collision renumberings.
    void assignDiscoveredModIds(std::vector<DiscoveredMod>& discoveredMods,
                                std::vector<ModIdRenumbering>* collisionRecords)
    {
        std::vector<ModIdCandidate> idCandidates;
        idCandidates.reserve(discoveredMods.size());

        for (const DiscoveredMod& candidate : discoveredMods) {
            const bool hasDeclaredId = candidate.manifest.isValid() && !candidate.manifest.getId().empty();
            idCandidates.push_back(ModIdCandidate{
                .declaredId = hasDeclaredId ? candidate.manifest.getId() : std::string{},
                .folderName = candidate.name,
                .sortKey = candidate.path.generic_string(),
            });
        }

        const std::vector<std::string> assignedIds = assignModIds(idCandidates, collisionRecords);
        for (std::size_t index = 0; index < discoveredMods.size(); ++index)
            discoveredMods[index].id = assignedIds[index];
    }

    // Resolves dependency order for discoveredMods against loaderVersion.
    ResolutionResult resolveDiscoveredMods(const std::vector<DiscoveredMod>& discoveredMods,
                                           const SemVer& loaderVersion)
    {
        std::vector<ResolverInput> resolverInputs;
        resolverInputs.reserve(discoveredMods.size());

        for (const DiscoveredMod& candidate : discoveredMods)
            resolverInputs.push_back(ResolverInput{ candidate.id, &candidate.manifest });

        return resolve(resolverInputs, loaderVersion);
    }

} // namespace crabe::domain
