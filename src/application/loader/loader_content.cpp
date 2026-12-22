/*
** CrabeLoader
** File description:
** Implements load overrides and chunk patches: changing a chunk before the game compiles it.
** Both are keyed on something recognisable inside the chunk, because the game names few of them.
** Compiles nothing; chunk detours live in src/infrastructure/scripting/lua_call.cpp.
**
** Authors: @LucasLhomme
*/

#include <cctype>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "application/scripting/gateway.hpp"
#include "application/loader/loader.hpp"
#include "domain/mods/mod_entry.hpp"
#include "shared/logger.hpp"

namespace crabe::application {

namespace {

    using Rules = std::vector<ChunkRule>;

    // Adds a rule, replacing the source if `key` is already registered.
    void upsert(Rules& rules, std::string key, std::string source, std::string label)
    {
        if (key.empty())
            return;

        for (auto& rule : rules) {
            if (rule.key == key) {
                rule.source = std::move(source);
                rule.label = std::move(label);
                return;
            }
        }
        rules.push_back({std::move(key), std::move(source), std::move(label)});
    }

    // Appends source to an existing rule with the same key, or adds a new one.
    // Chunk patches compose additively so multiple mods can patch the same table.
    void appendPatchRule(Rules& rules, std::string key, std::string source, std::string label)
    {
        if (key.empty())
            return;

        for (auto& rule : rules) {
            if (rule.key == key) {
                rule.source += "\n" + source;
                if (!label.empty()) {
                    if (!rule.label.empty())
                        rule.label += " + ";
                    rule.label += label;
                }
                return;
            }
        }
        rules.push_back({std::move(key), std::move(source), std::move(label)});
    }

    // First rule whose key appears anywhere in the chunk source, or nullptr.
    // Reads the caller's buffer in place -- this runs on every chunk the game
    // compiles, ~1500 per boot.
    const ChunkRule* findByContent(const Rules& rules, const char* buff, size_t size)
    {
        if (!buff || size == 0 || rules.empty())
            return nullptr;

        std::string_view haystack(buff, size);
        for (const auto& rule : rules) {
            if (haystack.find(rule.key) != std::string_view::npos)
                return &rule;
        }
        return nullptr;
    }

    // Whole file as a string. Returns false, having logged why, when the file
    // cannot be opened or is empty -- both mean "skip this one, keep going".
    bool readTextFile(const std::filesystem::path& path, const char* folder, std::string& out)
    {
        crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
        std::string name = path.filename().string();

        std::ifstream file(path, std::ios::binary);
        if (!file) {
            logger.warning("Loader: {}/{} could not be opened, skipping.", folder, name);
            return false;
        }

        out.assign((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (out.empty()) {
            logger.warning("Loader: {}/{} is empty, skipping.", folder, name);
            return false;
        }
        return true;
    }

}

void Loader::registerLoadOverride(std::string matchSubstring, std::string replacement,
                                  std::string label)
{
    upsert(_loadOverrides, std::move(matchSubstring), std::move(replacement), std::move(label));
}

void Loader::clearLoadOverrides()
{
    _loadOverrides.clear();
}

const std::string* Loader::findLoadOverride(const char* buff, size_t size) const
{
    const ChunkRule* rule = findByContent(_loadOverrides, buff, size);
    return rule ? &rule->source : nullptr;
}

std::string ChunkPatchStore::normalizeChunkName(std::string_view raw)
{
    if (!raw.empty() && raw.front() == '@')
        raw.remove_prefix(1);

    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        if (ch == '\\')
            out.push_back('/');
        else
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }

    while (out.size() >= 2 && out[0] == '.' && out[1] == '/')
        out.erase(0, 2);

    return out;
}

void ChunkPatchStore::registerChunkPatch(std::string matchSubstring, std::string patchSource,
                                         std::string label)
{
    appendPatchRule(_chunkPatches, std::move(matchSubstring), std::move(patchSource), std::move(label));
}

void ChunkPatchStore::registerNamedPatch(std::string exactName, std::string patchSource,
                                         std::string label)
{
    std::string normalizedKey = normalizeChunkName(exactName);
    if (normalizedKey.empty())
        return;

    _namedPatches.push_back(ChunkRule{ std::move(normalizedKey), std::move(patchSource), std::move(label) });
}

void ChunkPatchStore::armPatchIfMatched(const char* buff, size_t size, int depth)
{
    if (!buff || size == 0 || _chunkPatches.empty())
        return;

    std::string_view haystack(buff, size);
    for (const ChunkRule& rule : _chunkPatches) {
        if (haystack.find(rule.key) != std::string_view::npos)
            _armedPatches.push_back(ArmedPatch{ rule, depth });
    }
}

void ChunkPatchStore::armPatchIfNameMatched(const char* name, int depth)
{
    if (!name || _namedPatches.empty())
        return;

    const std::string cleanName = normalizeChunkName(name);
    if (cleanName.empty())
        return;

    for (const ChunkRule& rule : _namedPatches) {
        if (rule.key == cleanName) {
            crabe::shared::Logger::getInstance().debug(
                "Loader: armed named patch '{}' for '{}' at depth {}.", rule.label, cleanName, depth);
            _armedPatches.push_back(ArmedPatch{ rule, depth });
        }
    }
}

std::vector<ChunkRule> ChunkPatchStore::takePatchesForDepth(int depth)
{
    while (!_armedPatches.empty() && _armedPatches.back().depth > depth)
        _armedPatches.pop_back();

    if (_armedPatches.empty() || _armedPatches.back().depth != depth)
        return {};

    size_t first = _armedPatches.size();
    while (first > 0 && _armedPatches[first - 1].depth == depth)
        --first;

    std::vector<ChunkRule> matched;
    matched.reserve(_armedPatches.size() - first);
    for (size_t i = first; i < _armedPatches.size(); ++i)
        matched.push_back(std::move(_armedPatches[i].rule));

    _armedPatches.erase(_armedPatches.begin() + static_cast<std::ptrdiff_t>(first),
                        _armedPatches.end());
    return matched;
}

std::optional<ChunkRule> ChunkPatchStore::takePatchForDepth(int depth)
{
    std::vector<ChunkRule> rules = takePatchesForDepth(depth);
    if (rules.empty())
        return std::nullopt;

    ChunkRule combined = std::move(rules.front());
    for (size_t i = 1; i < rules.size(); ++i) {
        combined.source += "\n";
        combined.source += rules[i].source;
        if (!rules[i].label.empty()) {
            if (!combined.label.empty())
                combined.label += " + ";
            combined.label += rules[i].label;
        }
    }
    return combined;
}

void ChunkPatchStore::clear()
{
    _chunkPatches.clear();
    _namedPatches.clear();
    _armedPatches.clear();
}

void Loader::registerChunkPatch(std::string matchSubstring, std::string patchSource,
                                std::string label)
{
    _patchStore.registerChunkPatch(std::move(matchSubstring), std::move(patchSource), std::move(label));
}

void Loader::armPatchIfMatched(const char* buff, size_t size, int depth)
{
    _patchStore.armPatchIfMatched(buff, size, depth);
}

std::vector<Loader::ChunkRule> Loader::takePatchesForDepth(int depth)
{
    return _patchStore.takePatchesForDepth(depth);
}

std::optional<Loader::ChunkRule> Loader::takePatchForDepth(int depth)
{
    return _patchStore.takePatchForDepth(depth);
}

void Loader::clearChunkPatches()
{
    _patchStore.clear();
}

void Loader::registerNamedPatch(std::string exactName, std::string patchSource,
                                std::string label)
{
    _patchStore.registerNamedPatch(std::move(exactName), std::move(patchSource), std::move(label));
}

void Loader::armPatchIfNameMatched(const char* name, int depth)
{
    _patchStore.armPatchIfNameMatched(name, depth);
}

    // Registers load overrides and chunk patches discovered within a directory.
    void loadOverridesFromDirectory(Loader& loader, const std::filesystem::path& folder, const std::string& labelPrefix)
    {
        crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
        size_t loadedOverrides = 0;
        size_t loadedPatches = 0;

        for (const auto& entry : std::filesystem::directory_iterator(folder)) {
            if (!entry.is_regular_file())
                continue;

            bool isOverride = entry.path().extension() == ".lua";
            bool isPatch = entry.path().extension() == ".patch";
            if (!isOverride && !isPatch)
                continue;

            std::string content;
            if (!readTextFile(entry.path(), labelPrefix.c_str(), content))
                continue;

            std::string matchHint = entry.path().stem().string();
            std::string label = labelPrefix + "/" + matchHint;
            if (isOverride) {
                loader.registerLoadOverride(matchHint, std::move(content), label);
                ++loadedOverrides;
            } else {
                loader.registerChunkPatch(matchHint, std::move(content), label);
                ++loadedPatches;
            }
        }

        if (loadedOverrides > 0 || loadedPatches > 0) {
            logger.info("Loader: {} override(s) and {} patch(es) registered from {}.",
                        loadedOverrides, loadedPatches, labelPrefix);
        }
    }

    // One characters/*.lua, isolated: its own function scope and its own pcall, so
    // an error in it no longer aborts the files after it. The error is collected
    // under the file's name; the origin sits in a long bracket no name can close.
    std::string guardedCharacterSource(const std::string& origin, const std::string& content)
    {
        return "do local ok, err = pcall(function()\n" + content +
               "\nend) if not ok then _crabeCharErrors = _crabeCharErrors .. "
               "\"\\n  [[\" .. [==[" + origin + "]==] .. \"]] \" .. tostring(err) end end\n";
    }

    // Runs the guarded files in one chunk, logging collected errors without aborting
    // the entire VirtualReaderPC_Data catalog so other characters remain playable.
    std::string characterScript(const std::string& skuTable, const std::string& guardedFiles)
    {
        return skuTable + "local _crabeCharErrors = \"\"\n" + guardedFiles +
               "if _crabeCharErrors ~= \"\" then\n"
               "  if Crabe and Crabe.write then Crabe.write(\"[ERROR] characters/*.lua failed:\" .. _crabeCharErrors) end\n"
               "  print(\"[ERROR] characters/*.lua failed:\" .. _crabeCharErrors)\n"
               "end\n";
    }

    // Every characters/*.lua in one folder: exposeCharacter declarations go to
    // `exposed` for the registry, guarded sources are appended to `combined`.
    void loadCharactersFromDirectory(const std::filesystem::path& folder,
                                     const std::string& labelPrefix,
                                     std::vector<gateway::Entry>& exposed,
                                     std::string& combined)
    {
        for (const auto& entry : std::filesystem::directory_iterator(folder)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".lua")
                continue;

            std::string content;
            if (!readTextFile(entry.path(), labelPrefix.c_str(), content))
                continue;

            const std::string origin = labelPrefix + "/" + entry.path().filename().string();
            for (auto& exposedEntry : gateway::parseExposedCharacters(content)) {
                exposedEntry.origin = origin;
                exposed.push_back(std::move(exposedEntry));
            }

            combined += guardedCharacterSource(origin, content);
        }
    }

// Scans active mods for character definitions and arms the VirtualReader catalog patch.
void Loader::loadCharactersFromDisk()
{
    constexpr const char* kTargetName = "Presentation/VirtualReaderPC_Data.lua";

    crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
    std::vector<gateway::Entry> exposed;
    std::string combined;

    std::filesystem::path modsFolder = std::filesystem::current_path() / "mods";
    if (std::filesystem::exists(modsFolder)) {
        for (const auto& entry : std::filesystem::directory_iterator(modsFolder)) {
            if (!entry.is_directory())
                continue;
            std::string modName = entry.path().filename().string();
            if (modName.empty() || modName[0] == '.' || modName[0] == '_')
                continue;

            const auto manifestPath = entry.path() / "mod.json";
            if (std::filesystem::exists(manifestPath)) {
                std::string manifestContent;
                if (readTextFile(manifestPath, modName.c_str(), manifestContent)) {
                    auto manifestChars = gateway::parseManifestCharacters(manifestContent, modName + "/mod.json");
                    for (auto& mChar : manifestChars) {
                        combined += guardedCharacterSource(mChar.origin, gateway::buildExposeCallLua(mChar));
                        exposed.push_back(std::move(mChar));
                    }
                }
            }

            for (const std::string_view sub : crabe::domain::kCharacterDirectories) {
                auto subPath = entry.path() / sub;
                if (std::filesystem::exists(subPath)) {
                    loadCharactersFromDirectory(subPath, modName + "/" + std::string(sub),
                                                exposed, combined);
                    break;
                }
            }
        }
    }

    gateway::clearCustomAvatarSkus();
    if (exposed.empty() && combined.empty()) {
        logger.debug("Loader: no characters/*.lua or character manifests found; the character grid is left alone.");
        return;
    }

    for (const std::string& issue : gateway::resolveSkus(exposed))
        logger.error("Loader: characters: {}", issue);

    const std::string actorListPatch = gateway::buildActorListPatchLua(exposed);
    if (!actorListPatch.empty()) {
        registerChunkPatch("ActorList", actorListPatch, "auto ActorList");
        logger.info("Loader: registered auto-patch for ActorList.");
    }
    const std::string dataMapPatch = gateway::buildDataMapPatchLua(exposed);
    if (!dataMapPatch.empty()) {
        registerChunkPatch("DataMap", dataMapPatch, "auto DataMap");
        logger.info("Loader: registered auto-patch for DataMap.");
    }

    _characterInjectionScript = characterScript(gateway::buildSkuTableLua(exposed), combined);
    registerNamedPatch(kTargetName, _characterInjectionScript, "characters/");
    registerChunkPatch(gateway::containerKey(), gateway::buildInjectionLua(exposed),
                       "figure registry");
    logger.info("Loader: {} total character definition(s) registered.", exposed.size());
}

// Scans skilltrees and mod folders for chunk overrides and patches.
void Loader::loadOverridesFromDisk()
{
    std::filesystem::path rootFolder = std::filesystem::current_path() / "skilltrees";
    if (std::filesystem::exists(rootFolder)) {
        loadOverridesFromDirectory(*this, rootFolder, "skilltrees");
    }

    std::filesystem::path modsFolder = std::filesystem::current_path() / "mods";
    if (!std::filesystem::exists(modsFolder))
        return;

    for (const auto& entry : std::filesystem::directory_iterator(modsFolder)) {
        if (!entry.is_directory())
            continue;
        std::string modName = entry.path().filename().string();
        if (modName.empty() || modName[0] == '.' || modName[0] == '_')
            continue;

        for (const std::string_view sub : crabe::domain::kSkillTreeDirectories) {
            auto subPath = entry.path() / sub;
            if (std::filesystem::exists(subPath)) {
                loadOverridesFromDirectory(*this, subPath, modName + "/" + std::string(sub));
                break;
            }
        }
    }
}

} // namespace crabe::application

