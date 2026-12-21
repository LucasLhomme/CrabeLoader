/*
** CrabeLoader
** File description:
** Implements the in-memory virtual file system indexer and fast O(1) asset resolver.
** Normalizes relative and absolute game paths to match loose files inside active mods.
** Intercepts no Win32 calls itself; the hooks are in infrastructure/vfs_hook.cpp.
**
** Authors: @LucasLhomme, @Weresthebeef
*/

#include "infrastructure/vfs/vfs_override_manager.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <system_error>

#include "shared/logger.hpp"
#include "third_party/json.hpp"
#include <cstring>

namespace crabe::infrastructure {

namespace {

// Lowercases, converts backslashes to forward slashes, trims whitespace, and deduplicates slashes.
std::string canonicalizeSeparatorsAndCase(std::string_view path) noexcept
{
    std::string normalized;
    normalized.reserve(path.size());

    for (char c : path) {
        if (c == '\\')
            normalized.push_back('/');
        else
            normalized.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }

    const size_t start = normalized.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
        return {};

    const size_t end = normalized.find_last_not_of(" \t\r\n");
    normalized = normalized.substr(start, end - start + 1);

    std::string deduplicated;
    deduplicated.reserve(normalized.size());
    bool lastWasSlash = false;
    for (char c : normalized) {
        if (c == '/') {
            if (!lastWasSlash)
                deduplicated.push_back(c);
            lastWasSlash = true;
        } else {
            deduplicated.push_back(c);
            lastWasSlash = false;
        }
    }

    return deduplicated;
}

// Known root-relative directories whose path prefix must be preserved on drive-letter paths.
constexpr std::array<std::string_view, 4> kPreservedRootPrefixes = {
    "/sound/",
    "/dialog/",
    "/streams/",
    "/bundles/",
};

} // namespace

// Returns the singleton instance of VfsOverrideManager.
VfsOverrideManager& VfsOverrideManager::get() noexcept
{
    static VfsOverrideManager instance;
    return instance;
}

// Normalizes a path into a canonical virtual asset key.
std::string VfsOverrideManager::normalizeVirtualPath(std::string_view path) noexcept
{
    if (path.empty())
        return {};

    std::string normalized = canonicalizeSeparatorsAndCase(path);
    if (normalized.empty())
        return {};

    while (normalized.starts_with("./"))
        normalized.erase(0, 2);

    constexpr std::string_view kAssetsToken = "/assets/";
    const size_t assetsPos = normalized.find(kAssetsToken);
    if (assetsPos != std::string::npos) {
        normalized = normalized.substr(assetsPos + kAssetsToken.size());
    } else if (normalized.starts_with("assets/")) {
        normalized = normalized.substr(7);
    } else if (normalized.size() >= 2 && normalized[1] == ':') {
        if (normalized.find("/mods/") != std::string::npos)
            return {};

        // Preserve distinguishing relative subpaths (e.g. bundles/_root_.zip vs _root_.zip,
        // sound/dialog/..., sound/streams/..., sound/init.bnk) instead of collapsing to basename.
        bool preserved = false;
        for (const std::string_view prefix : kPreservedRootPrefixes) {
            const size_t pos = normalized.rfind(prefix);
            if (pos != std::string::npos) {
                normalized = normalized.substr(pos + 1);
                preserved = true;
                break;
            }
        }
        if (!preserved) {
            const size_t lastSlash = normalized.rfind('/');
            if (lastSlash != std::string::npos && lastSlash + 1 < normalized.size())
                normalized = normalized.substr(lastSlash + 1);
        }
    }

    while (normalized.starts_with("./"))
        normalized.erase(0, 2);

    while (normalized.starts_with('/'))
        normalized.erase(0, 1);

    while (normalized.ends_with('/'))
        normalized.pop_back();

    return normalized;
}

// Initializes the VFS override manager with the root directory of the game.
void VfsOverrideManager::initialize(const std::filesystem::path& gameRoot)
{
    std::filesystem::path modsFolder;
    {
        std::unique_lock<std::shared_mutex> lock(_mutex);
        _gameRoot = gameRoot;
        _normalizedGameRoot = canonicalizeSeparatorsAndCase(gameRoot.generic_string());
        while (_normalizedGameRoot.ends_with('/'))
            _normalizedGameRoot.pop_back();
        modsFolder = gameRoot / "mods";
    }

    scanModsDirectory(modsFolder);
    _initialized.store(true, std::memory_order_release);
}

// Returns whether initial indexing via initialize() has completed.
bool VfsOverrideManager::isInitialized() const noexcept
{
    return _initialized.load(std::memory_order_acquire);
}

// Scans the mods directory recursively to index asset overrides.
void VfsOverrideManager::scanModsDirectory(const std::filesystem::path& modsFolder)
{
    crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
    std::error_code ec;

    if (!std::filesystem::exists(modsFolder, ec) || !std::filesystem::is_directory(modsFolder, ec))
        return;

    std::vector<std::filesystem::path> modDirs;
    for (const auto& entry : std::filesystem::directory_iterator(modsFolder, ec)) {
        if (ec)
            break;
        if (!entry.is_directory(ec))
            continue;

        std::string dirName = entry.path().filename().string();
        if (dirName.empty() || dirName[0] == '.' || dirName[0] == '_')
            continue;

        modDirs.push_back(entry.path());
    }

    std::ranges::sort(modDirs, [](const auto& a, const auto& b) {
        return a.filename().string() < b.filename().string();
    });

    std::unordered_map<std::string, OverrideEntry> fresh;

    for (const auto& modDir : modDirs) {
        const std::string modName = modDir.filename().string();
        bool allowLooseMaterials = false;
        try {
            const auto manifestPath = modDir / "mod.json";
            if (std::filesystem::exists(manifestPath) && std::filesystem::file_size(manifestPath) <= 1024 * 1024) {
                std::ifstream manifestFile(manifestPath);
                const auto manifest = nlohmann::json::parse(manifestFile, nullptr, false);
                if (manifest.is_object()) {
                    const auto flag = manifest.find("looseMaterialOverrides");
                    allowLooseMaterials = flag != manifest.end() && flag->is_boolean() && flag->get<bool>();
                }
            }
        } catch (...) { }

        for (const auto& fileEntry : std::filesystem::recursive_directory_iterator(modDir, ec)) {
            if (ec)
                break;
            if (!fileEntry.is_regular_file(ec))
                continue;

            std::filesystem::path relPath = std::filesystem::relative(fileEntry.path(), modDir, ec);
            if (ec)
                continue;

            std::string relStr = relPath.generic_string();
            if (relStr == "mod.json" || relStr == "manifest.json")
                continue;
            if (relPath.extension() == ".asi" || relPath.extension() == ".ASI")
                continue;

            std::string virtualKey = normalizeVirtualPath(relStr);
            if (virtualKey.empty())
                continue;

            auto registerKey = [&](const std::string& key) {
                if (key.empty()) return;
                auto it = fresh.find(key);
                if (it != fresh.end()) {
                    logger.info("VFS: Override: '{}' -> '{}' (superseded '{}')",
                                key, fileEntry.path().string(), it->second.originMod);
                    it->second.physicalPath = fileEntry.path();
                    it->second.originMod = modName;
                    it->second.allowLooseMaterials = allowLooseMaterials;
                } else {
                    fresh[key] = OverrideEntry{
                        .physicalPath = fileEntry.path(),
                        .originMod = modName,
                        .hitCount = 0,
                        .allowLooseMaterials = allowLooseMaterials
                    };
                }
            };

            registerKey(virtualKey);

            if (fileEntry.path().extension() == ".tbody") {
                const std::string filename = fileEntry.path().filename().string();
                const std::string lowerFilename = normalizeVirtualPath(filename);
                registerKey(lowerFilename);
                registerKey("textures/" + lowerFilename);
                if (lowerFilename.size() >= 2) {
                    const std::string prefix2 = lowerFilename.substr(0, 2);
                    registerKey("textures/" + prefix2 + "/" + lowerFilename);
                }
            }
        }
    }

    std::unique_lock<std::shared_mutex> lock(_mutex);
    for (auto& [key, entry] : fresh) {
        auto previous = _overrides.find(key);
        if (previous != _overrides.end())
            entry.hitCount = previous->second.hitCount;
    }
    _overrides = std::move(fresh);

    {
        std::unique_lock<std::shared_mutex> fastLock(_fastCacheMutex);
        _fastCache.clear();
    }

    logger.info("VFS: Indexed {} active virtual asset override(s) across {} mod directory(ies).",
                _overrides.size(), modDirs.size());
}

// Manually registers a virtual asset override mapping.
bool VfsOverrideManager::registerOverride(std::string_view virtualPath,
                                         const std::filesystem::path& physicalPath,
                                         std::string_view originMod)
{
    std::string key = normalizeVirtualPath(virtualPath);
    if (key.empty())
        return false;

    std::unique_lock<std::shared_mutex> lock(_mutex);
    _overrides[key] = OverrideEntry{
        .physicalPath = physicalPath,
        .originMod = std::string(originMod),
        .hitCount = 0
    };

    std::unique_lock<std::shared_mutex> fastLock(_fastCacheMutex);
    _fastCache.clear();
    return true;
}

// Resolves a requested asset path to an overridden physical file path.
bool VfsOverrideManager::resolve(std::string_view requestedPath,
                                 std::filesystem::path& outPhysicalPath) const noexcept
{
    {
        std::shared_lock<std::shared_mutex> fastLock(_fastCacheMutex);
        auto cacheIt = _fastCache.find(requestedPath);
        if (cacheIt != _fastCache.end()) {
            _resolutionCount.fetch_add(1, std::memory_order_relaxed);
            if (cacheIt->second.has_value()) {
                _hitCount.fetch_add(1, std::memory_order_relaxed);
                outPhysicalPath = cacheIt->second.value();
                return true;
            }
            return false;
        }
    }

    _resolutionCount.fetch_add(1, std::memory_order_relaxed);

    auto updateCache = [&](bool found) {
        std::unique_lock<std::shared_mutex> fastLock(_fastCacheMutex);
        if (found) {
            _fastCache.insert_or_assign(std::string(requestedPath), std::make_optional(outPhysicalPath));
        } else {
            _fastCache.insert_or_assign(std::string(requestedPath), std::nullopt);
        }
        return found;
    };

    std::shared_lock<std::shared_mutex> lock(_mutex);

    std::string key;
    if (!_normalizedGameRoot.empty() && requestedPath.size() >= 2 && requestedPath[1] == ':') {
        const std::string raw = canonicalizeSeparatorsAndCase(requestedPath);
        if (raw.size() > _normalizedGameRoot.size() + 1 &&
            raw.starts_with(_normalizedGameRoot) &&
            raw[_normalizedGameRoot.size()] == '/') {
            const std::string_view relative = std::string_view(raw).substr(_normalizedGameRoot.size() + 1);
            if (relative.starts_with("mods/"))
                return updateCache(false);
            key = normalizeVirtualPath(relative);
        } else {
            key = normalizeVirtualPath(raw);
        }
    } else {
        key = normalizeVirtualPath(requestedPath);
    }

    if (key.empty())
        return updateCache(false);

    auto tryLookup = [&](const std::string& candidate) -> bool {
        auto it = _overrides.find(candidate);
        if (it == _overrides.end())
            return false;
        _hitCount.fetch_add(1, std::memory_order_relaxed);
        ++it->second.hitCount;
        outPhysicalPath = it->second.physicalPath;

        std::lock_guard<std::mutex> lastLock(_lastRedirectedMutex);
        _lastRedirected = candidate;
        return true;
    };

    if (tryLookup(key))
        return updateCache(true);

    // Wwise dialogue and streamed media live under sound/ in the PC asset layout;
    // alias dialog/... and streams/... lookups to sound/dialog/... and sound/streams/...
    if (key.starts_with("dialog/") || key.starts_with("streams/")) {
        const std::string soundKey = "sound/" + key;
        if (tryLookup(soundKey))
            return updateCache(true);
    }

    if (key.ends_with(".tbody")) {
        const size_t lastSlash = key.rfind('/');
        const std::string filename = (lastSlash != std::string::npos) ? key.substr(lastSlash + 1) : key;

        if (tryLookup(filename))
            return updateCache(true);

        const std::string texKey = "textures/" + filename;
        if (tryLookup(texKey))
            return updateCache(true);
    }

    return updateCache(false);
}

// Resolves a requested asset path and returns an optional path if found.
std::optional<std::filesystem::path> VfsOverrideManager::resolve(
    std::string_view requestedPath) const noexcept
{
    std::filesystem::path result;
    if (resolve(requestedPath, result))
        return result;
    return std::nullopt;
}

// Evaluates whether an engine file open should redirect to a readable loose override file.
VfsOverrideManager::LooseOpenDecision VfsOverrideManager::decideLooseOpen(
    std::string_view requestedPath,
    std::uint32_t openFlags,
    bool looseOverPacked) const noexcept
{
    LooseOpenDecision decision{.redirect = false, .resolvedPath = {}, .openFlags = openFlags};
    if (!looseOverPacked || requestedPath.empty() || (openFlags & kOpenFlagWrite) != 0u)
        return decision;

    try {
        std::filesystem::path overridePath;
        if (!resolve(requestedPath, overridePath))
            return decision;

        std::error_code ec;
        if (!std::filesystem::is_regular_file(overridePath, ec) || ec)
            return decision;

        std::ifstream probe(overridePath, std::ios::binary);
        if (!probe.is_open())
            return decision;

        decision.redirect = true;
        decision.resolvedPath = std::move(overridePath);
        decision.openFlags = openFlags | kOpenFlagLoose;
        return decision;
    } catch (...) {
        return LooseOpenDecision{.redirect = false, .resolvedPath = {}, .openFlags = openFlags};
    }
}

// Reads the full binary content of an overridden asset file into memory.
std::optional<std::vector<std::uint8_t>> VfsOverrideManager::readOverrideBytes(
    std::string_view requestedPath, bool materialRequest) const noexcept
{
    constexpr std::streamoff kMaxOverrideBytes = 256LL * 1024 * 1024;
    std::filesystem::path physical;

    if (materialRequest) {
        const auto key = normalizeVirtualPath(requestedPath);
        if (!key.ends_with(".mtb") ||
            !(key.starts_with("ui/icons/") || key.starts_with("ui/virtualreadercharacters/")))
            return std::nullopt;
        std::shared_lock<std::shared_mutex> lock(_mutex);
        const auto entry = _overrides.find(key);
        if (entry == _overrides.end() || !entry->second.allowLooseMaterials)
            return std::nullopt;
        physical = entry->second.physicalPath;
    }
    else if (!resolve(requestedPath, physical))
        return std::nullopt;

    try {
        std::ifstream in(physical, std::ios::binary | std::ios::ate);
        if (!in)
            return std::nullopt;

        const std::streamoff length = in.tellg();
        if (length <= 0 || length > kMaxOverrideBytes)
            return std::nullopt;

        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
        in.seekg(0);
        if (!in.read(reinterpret_cast<char*>(bytes.data()), length))
            return std::nullopt;
        if (materialRequest) {
            if (bytes.size() < 16 || std::memcmp(bytes.data(), "BNDL", 4) != 0)
                return std::nullopt;
            std::uint32_t version = 0, declaredSize = 0;
            std::memcpy(&version, bytes.data() + 4, 4);
            std::memcpy(&declaredSize, bytes.data() + 8, 4);
            if (version != 1 || declaredSize != bytes.size())
                return std::nullopt;
        }
        return bytes;
    } catch (...) {
        return std::nullopt;
    }
}

// Returns the total number of currently registered asset overrides.
std::size_t VfsOverrideManager::getOverrideCount() const noexcept
{
    std::shared_lock<std::shared_mutex> lock(_mutex);
    return _overrides.size();
}

// Returns runtime performance and lookup statistics for the VFS.
VfsOverrideManager::VfsStats VfsOverrideManager::getStats() const noexcept
{
    std::shared_lock<std::shared_mutex> lock(_mutex);
    return VfsStats{
        .totalOverrides = _overrides.size(),
        .totalResolutions = _resolutionCount.load(std::memory_order_relaxed),
        .totalHits = _hitCount.load(std::memory_order_relaxed)
    };
}

// Returns a snapshot of all active override entries.
std::vector<std::pair<std::string, VfsOverrideManager::OverrideEntry>>
VfsOverrideManager::getActiveOverrides() const
{
    std::shared_lock<std::shared_mutex> lock(_mutex);
    std::vector<std::pair<std::string, OverrideEntry>> entries;
    entries.reserve(_overrides.size());

    for (const auto& [k, v] : _overrides)
        entries.emplace_back(k, v);

    return entries;
}

// Returns the canonical virtual path of the most recently redirected file.
std::string VfsOverrideManager::getLastRedirectedFile() const
{
    std::lock_guard<std::mutex> lock(_lastRedirectedMutex);
    return _lastRedirected;
}

// Clears all registered overrides and resets lookup statistics.
void VfsOverrideManager::clear() noexcept
{
    std::unique_lock<std::shared_mutex> lock(_mutex);
    _overrides.clear();
    _gameRoot.clear();
    _normalizedGameRoot.clear();
    _initialized.store(false, std::memory_order_release);
    _resolutionCount.store(0, std::memory_order_relaxed);
    _hitCount.store(0, std::memory_order_relaxed);

    std::unique_lock<std::shared_mutex> fastLock(_fastCacheMutex);
    _fastCache.clear();

    std::lock_guard<std::mutex> lastLock(_lastRedirectedMutex);
    _lastRedirected.clear();
}

} // namespace crabe::infrastructure
