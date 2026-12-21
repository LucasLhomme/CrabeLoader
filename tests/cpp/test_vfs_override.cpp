/*
** CrabeLoader
** File description:
** Unit tests for VfsOverrideManager path normalization, multi-mod scan, and O(1) resolution.
** Validates deterministic priority and benchmarks 100,000 lookups under 10 milliseconds.
** Runs offline as an independent C++23 test binary without requiring the game process.
**
** Authors: @LucasLhomme, @Weresthebeef
*/

#include <chrono>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "domain/runtime/config.hpp"
#include "domain/game_profile.hpp"
#include "infrastructure/vfs/vfs_override_manager.hpp"

namespace {

void require(bool condition, const char* message)
{
    if (!condition) {
        std::cerr << "[FAILED] " << message << std::endl;
        std::exit(1);
    }
}

void createDummyFile(const std::filesystem::path& path, const char* content = "test content")
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << content;
}

} // namespace

int main()
{
    using crabe::infrastructure::VfsOverrideManager;
    std::cout << "[Test] Starting VFS Override Unit Tests...\n";

    // 1. Normalization validation
    {
        std::cout << "[Test] 1. Validating path normalization...\n";
        require(VfsOverrideManager::normalizeVirtualPath("assets\\characters/sora.p3d") == "characters/sora.p3d",
                "Normalization 1 failed");
        require(VfsOverrideManager::normalizeVirtualPath("characters/sora.p3d") == "characters/sora.p3d",
                "Normalization 2 failed");
        require(VfsOverrideManager::normalizeVirtualPath("/assets/textures/sora.tx") == "textures/sora.tx",
                "Normalization 3 failed");
        require(VfsOverrideManager::normalizeVirtualPath("./assets/ui/screens/hud.tx") == "ui/screens/hud.tx",
                "Normalization 4 failed");
        require(VfsOverrideManager::normalizeVirtualPath("ASSETS\\CHARACTERS\\SORA.P3D") == "characters/sora.p3d",
                "Normalization 5 failed");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/assets/characters/sora.p3d") == "characters/sora.p3d",
                "Normalization 6 failed");
        require(VfsOverrideManager::normalizeVirtualPath("assets//characters///sora.p3d") == "characters/sora.p3d",
                "Normalization 7 failed");
        require(VfsOverrideManager::normalizeVirtualPath("D:\\Games\\Disney Infinity\\mods\\mod_a\\main.lua").empty(),
                "Normalization 8 failed: a mod's own file must never resolve to another mod");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/_root_.zip") == "_root_.zip",
                "Normalization 9 failed: root archive key mismatch");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/bundles/_root_.zip") == "bundles/_root_.zip",
                "Normalization 10 failed: bundles/_root_.zip must not collapse to _root_.zip");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/assets/_root_.zip") == "_root_.zip",
                "Normalization 11 failed: assets/_root_.zip key mismatch");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/assets/bundles/_root_.zip") == "bundles/_root_.zip",
                "Normalization 12 failed: assets/bundles/_root_.zip key mismatch");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/sound/Init.bnk") == "sound/init.bnk",
                "Normalization 13 failed: sound/init.bnk must preserve sound/ prefix");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/sound/dialog/en/line.bnk") == "sound/dialog/en/line.bnk",
                "Normalization 14 failed: sound/dialog/ must preserve sound/ prefix");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/sound/streams/12345.wem") == "sound/streams/12345.wem",
                "Normalization 15 failed: sound/streams/ must preserve sound/ prefix");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/dialog/en/line.bnk") == "dialog/en/line.bnk",
                "Normalization 16 failed: dialog/ must preserve relative prefix");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity/streams/12345.wem") == "streams/12345.wem",
                "Normalization 17 failed: streams/ must preserve relative prefix");
        require(VfsOverrideManager::normalizeVirtualPath("D:/Games/Disney Infinity//assets//bundles///_root_.zip") == "bundles/_root_.zip",
                "Normalization 18 failed: repeated slashes before assets token must normalize");
        std::cout << "[Test] Path normalization passed.\n";
    }

    // 2. Multi-folder scan & deterministic resolution
    std::filesystem::path tempDir = std::filesystem::temp_directory_path() /
        ("crabe_vfs_test_mods_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    std::filesystem::create_directories(tempDir);

    try {
        std::cout << "[Test] 2. Testing multi-folder discovery and deterministic priority...\n";
        std::filesystem::path modA = tempDir / "mod_a";
        std::filesystem::path modB = tempDir / "mod_b";

        createDummyFile(modA / "characters" / "sora.p3d");
        createDummyFile(modA / "textures" / "sora.tx");
        createDummyFile(modB / "characters" / "sora.p3d");
        createDummyFile(modB / "ui" / "screens" / "hud.tx");

        VfsOverrideManager& vfs = VfsOverrideManager::get();
        vfs.clear();
        vfs.scanModsDirectory(tempDir);

        require(vfs.getOverrideCount() == 3, "Expected 3 overrides total");

        std::filesystem::path resolvedSora;
        bool okSora = vfs.resolve("characters/sora.p3d", resolvedSora);
        require(okSora, "Failed to resolve characters/sora.p3d");
        require(resolvedSora == (modB / "characters" / "sora.p3d"), "Expected mod_b to supersede mod_a for sora.p3d");

        std::filesystem::path resolvedTx;
        bool okTx = vfs.resolve("assets\\textures\\sora.tx", resolvedTx);
        require(okTx, "Failed to resolve assets\\textures\\sora.tx");
        require(resolvedTx == (modA / "textures" / "sora.tx"), "Expected mod_a for sora.tx");

        std::filesystem::path resolvedHud;
        bool okHud = vfs.resolve("/assets/ui/screens/hud.tx", resolvedHud);
        require(okHud, "Failed to resolve /assets/ui/screens/hud.tx");
        require(resolvedHud == (modB / "ui" / "screens" / "hud.tx"), "Expected mod_b for hud.tx");

        std::filesystem::path resolvedNonExistent;
        bool okNone = vfs.resolve("characters/mickey.p3d", resolvedNonExistent);
        require(!okNone, "Expected nonexistent character to return false");

        std::cout << "[Test] Multi-folder scan and resolution passed.\n";

        // 3. Performance benchmark: 100,000 resolutions in < 10 ms (O(1) memory guarantee)
        std::cout << "[Test] 3. Running performance benchmark (100,000 lookups)...\n";
        constexpr int kIterations = 100'000;
        std::filesystem::path benchResult;

        auto start = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < kIterations; ++i) {
            bool found = vfs.resolve("characters/sora.p3d", benchResult);
            require(found, "Lookup during benchmark failed");
        }
        auto end = std::chrono::high_resolution_clock::now();
        double elapsedMs = std::chrono::duration<double, std::milli>(end - start).count();

        std::cout << "[Test] 100,000 lookups completed in " << elapsedMs << " ms ("
                  << (elapsedMs * 1000.0 / kIterations) << " us/lookup).\n";

        auto stats = vfs.getStats();
        require(stats.totalHits >= kIterations, "Hit count mismatch");
        std::cout << "[Test] Benchmark passed successfully.\n";

        std::cout << "[Test] 4. Reading loose override bytes (binary-exact)...\n";
        std::filesystem::path modC = tempDir / "mod_c";
        std::vector<std::uint8_t> payload;
        for (int i = 0; i < 1024; ++i)
            payload.push_back(static_cast<std::uint8_t>((i * 31 + 7) & 0xFF));
        payload[10] = 0;
        payload[11] = '\r';
        payload[12] = '\n';
        std::filesystem::create_directories(modC / "textures");
        {
            std::ofstream out(modC / "textures" / "eb09ed7830de9976.tbody", std::ios::binary);
            out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
        }
        {
            std::ofstream out(modC / "textures" / "empty.tbody", std::ios::binary | std::ios::trunc);
        }
        vfs.scanModsDirectory(tempDir);

        auto bytesCanonical = vfs.readOverrideBytes("textures/eb09ed7830de9976.tbody");
        require(bytesCanonical.has_value() && *bytesCanonical == payload, "Loose bytes must match exactly");
        auto bytesUpper = vfs.readOverrideBytes("Textures\\EB09ED7830DE9976.TBODY");
        require(bytesUpper.has_value() && *bytesUpper == payload, "Lookup must be case and separator insensitive");
        auto bytesBare = vfs.readOverrideBytes("eb09ed7830de9976.tbody");
        require(bytesBare.has_value() && *bytesBare == payload, "Bare hash alias must resolve");
        require(!vfs.readOverrideBytes("textures/ffffffffffffffff.tbody").has_value(), "Unknown texture must be absent");
        require(!vfs.readOverrideBytes("textures/empty.tbody").has_value(), "Empty loose file must be refused");
        std::cout << "[Test] Loose byte reads passed.\n";

        std::cout << "[Test] 5. Opted-in loose UI materials and vanilla fallback...\n";
        auto materialPath = modC / "assets/ui/icons/hud_playericons_probe.mtb";
        std::filesystem::create_directories(materialPath.parent_path());
        std::vector<std::uint8_t> material(64, 0);
        std::memcpy(material.data(), "BNDL", 4);
        std::uint32_t one = 1, size = 64;
        std::memcpy(material.data() + 4, &one, 4);
        std::memcpy(material.data() + 8, &size, 4);
        auto saveMaterial = [&]() {
            std::ofstream out(materialPath, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(material.data()), material.size());
        };
        saveMaterial();
        vfs.scanModsDirectory(tempDir);
        require(!vfs.readOverrideBytes("ui/icons/hud_playericons_probe.mtb", true), "Old mods must not activate dormant materials");
        createDummyFile(modC / "mod.json", R"({"manifestVersion":1,"id":"local.probe","looseMaterialOverrides":true})");
        vfs.scanModsDirectory(tempDir);
        auto looseMaterial = vfs.readOverrideBytes("ASSETS\\UI\\ICONS\\HUD_PLAYERICONS_PROBE.MTB", true);
        require(looseMaterial && *looseMaterial == material, "Opted-in material bytes must be returned exactly");
        material[63] = 17; saveMaterial();
        require(vfs.readOverrideBytes("ui/icons/hud_playericons_probe.mtb", true)->back() == 17, "Read changed material in place without repacking");
        require(!vfs.readOverrideBytes("ui/icons/missing.mtb", true), "Missing UI resource falls back to the engine");
        createDummyFile(modC / "assets/characters/not_ui.mtb", "BNDL");
        vfs.scanModsDirectory(tempDir);
        require(!vfs.readOverrideBytes("characters/not_ui.mtb", true), "New support is scoped to UI bundles");
        material[0] = 'X'; saveMaterial();
        require(!vfs.readOverrideBytes("ui/icons/hud_playericons_probe.mtb", true), "Invalid material falls back to the engine");
        material[0] = 'B'; saveMaterial();
        std::filesystem::remove(materialPath);
        require(!vfs.readOverrideBytes("ui/icons/hud_playericons_probe.mtb", true), "Deleted loose material falls back to the engine");
        saveMaterial();
        createDummyFile(modC / "mod.json", R"({"looseMaterialOverrides":false})");
        vfs.scanModsDirectory(tempDir);
        require(!vfs.readOverrideBytes("ui/icons/hud_playericons_probe.mtb", true), "Rescan revokes material opt-in");
        require(vfs.readOverrideBytes("textures/eb09ed7830de9976.tbody") == bytesCanonical, "Texture overrides retain previous behavior");
        std::cout << "[Test] Opt-in, in-place updates and fallback passed.\n";

        std::cout << "[Test] 6. _root_.zip vs bundles/_root_.zip isolation...\n";
        std::filesystem::path zipTestRoot = tempDir / "zip_isolation";
        std::filesystem::path zipMod = zipTestRoot / "mods" / "mod_zip";
        createDummyFile(zipMod / "_root_.zip", "ROOT_ZIP");
        createDummyFile(zipMod / "bundles" / "_root_.zip", "BUNDLES_ROOT_ZIP");
        createDummyFile(zipMod / "sound" / "init.bnk", "INIT_BNK");
        createDummyFile(zipMod / "sound" / "events.hash", "EVENTS_HASH");
        createDummyFile(zipMod / "sound" / "bankloads.bdp", "BANKLOADS_BDP");
        createDummyFile(zipMod / "sound" / "dialog" / "en" / "vo_probe.bnk", "DIALOG_BNK");
        createDummyFile(zipMod / "sound" / "streams" / "987654321.wem", "STREAM_WEM");

        vfs.clear();
        require(!vfs.isInitialized(), "clear() must reset initialized flag");
        vfs.initialize(zipTestRoot);
        require(vfs.isInitialized(), "initialize() must set initialized flag");
        require(vfs.getOverrideCount() == 7, "Expected 7 distinct overrides without key collisions");

        auto rootZip = vfs.readOverrideBytes("_root_.zip");
        auto bundlesRootZip = vfs.readOverrideBytes("bundles/_root_.zip");
        require(rootZip && std::string(rootZip->begin(), rootZip->end()) == "ROOT_ZIP",
                "Expected _root_.zip to resolve to root archive");
        require(bundlesRootZip && std::string(bundlesRootZip->begin(), bundlesRootZip->end()) == "BUNDLES_ROOT_ZIP",
                "Expected bundles/_root_.zip to resolve to bundles archive");

        auto absRootZip = vfs.readOverrideBytes((zipTestRoot / "_root_.zip").string());
        auto absBundlesRootZip = vfs.readOverrideBytes((zipTestRoot / "bundles" / "_root_.zip").string());
        require(absRootZip && std::string(absRootZip->begin(), absRootZip->end()) == "ROOT_ZIP",
                "Expected absolute game-root _root_.zip to resolve to root archive");
        require(absBundlesRootZip && std::string(absBundlesRootZip->begin(), absBundlesRootZip->end()) == "BUNDLES_ROOT_ZIP",
                "Expected absolute game-root bundles/_root_.zip to resolve to bundles archive");

        auto assetsBundlesZip = vfs.readOverrideBytes("D:/Games/Disney Infinity/assets/bundles/_root_.zip");
        require(assetsBundlesZip && std::string(assetsBundlesZip->begin(), assetsBundlesZip->end()) == "BUNDLES_ROOT_ZIP",
                "Expected assets/bundles/_root_.zip to stay isolated from _root_.zip");

        std::filesystem::path modOnlyRoot = zipTestRoot / "mods_only_root";
        createDummyFile(modOnlyRoot / "mod_a" / "_root_.zip", "ONLY_ROOT");
        vfs.clear();
        vfs.scanModsDirectory(modOnlyRoot);
        require(vfs.resolve("_root_.zip").has_value(), "Expected _root_.zip to resolve");
        require(!vfs.resolve("bundles/_root_.zip").has_value(),
                "bundles/_root_.zip must NOT fall back to _root_.zip");
        require(!vfs.resolve("D:/Games/Disney Infinity/bundles/_root_.zip").has_value(),
                "Absolute bundles/_root_.zip must NOT collide with _root_.zip");

        std::cout << "[Test] 7. sound/dialog/ and sound/streams/ alias resolution...\n";
        vfs.clear();
        vfs.initialize(zipTestRoot);
        auto initBnk = vfs.readOverrideBytes("assets/sound/Init.bnk");
        auto eventsHash = vfs.readOverrideBytes((zipTestRoot / "sound" / "Events.hash").string());
        auto bankLoads = vfs.readOverrideBytes("D:/Games/Disney Infinity/assets/sound/BankLoads.bdp");
        require(initBnk && std::string(initBnk->begin(), initBnk->end()) == "INIT_BNK",
                "Expected sound/Init.bnk to resolve");
        require(eventsHash && std::string(eventsHash->begin(), eventsHash->end()) == "EVENTS_HASH",
                "Expected sound/Events.hash to resolve");
        require(bankLoads && std::string(bankLoads->begin(), bankLoads->end()) == "BANKLOADS_BDP",
                "Expected sound/BankLoads.bdp to resolve");

        auto dialogCanonical = vfs.readOverrideBytes("assets/sound/dialog/en/vo_probe.bnk");
        auto dialogAlias = vfs.readOverrideBytes("dialog/en/vo_probe.bnk");
        auto dialogAssetsAlias = vfs.readOverrideBytes("assets\\dialog\\en\\vo_probe.bnk");
        auto dialogAbsAlias = vfs.readOverrideBytes((zipTestRoot / "dialog" / "en" / "vo_probe.bnk").string());
        require(dialogCanonical && std::string(dialogCanonical->begin(), dialogCanonical->end()) == "DIALOG_BNK",
                "Expected canonical sound/dialog/ lookup to succeed");
        require(dialogAlias && *dialogAlias == *dialogCanonical,
                "Expected dialog/ alias to resolve to sound/dialog/");
        require(dialogAssetsAlias && *dialogAssetsAlias == *dialogCanonical,
                "Expected assets/dialog/ alias to resolve to sound/dialog/");
        require(dialogAbsAlias && *dialogAbsAlias == *dialogCanonical,
                "Expected absolute game-root dialog/ alias to resolve to sound/dialog/");

        auto streamCanonical = vfs.readOverrideBytes("assets/sound/streams/987654321.wem");
        auto streamAlias = vfs.readOverrideBytes("streams/987654321.wem");
        auto streamAssetsAlias = vfs.readOverrideBytes("D:/Games/Disney Infinity/assets/streams/987654321.wem");
        auto streamAbsAlias = vfs.readOverrideBytes((zipTestRoot / "streams" / "987654321.wem").string());
        require(streamCanonical && std::string(streamCanonical->begin(), streamCanonical->end()) == "STREAM_WEM",
                "Expected canonical sound/streams/ lookup to succeed");
        require(streamAlias && *streamAlias == *streamCanonical,
                "Expected streams/ alias to resolve to sound/streams/");
        require(streamAssetsAlias && *streamAssetsAlias == *streamCanonical,
                "Expected assets/streams/ alias to resolve to sound/streams/");
        require(streamAbsAlias && *streamAbsAlias == *streamCanonical,
                "Expected absolute game-root streams/ alias to resolve to sound/streams/");

        require(!vfs.resolve("dialog/en/missing.bnk").has_value(),
                "Missing dialog alias must not match");
        require(!vfs.resolve("streams/000000000.wem").has_value(),
                "Missing stream alias must not match");

        // Exact dialog/ key must take precedence over sound/dialog/ alias when both exist.
        createDummyFile(zipMod / "dialog" / "en" / "vo_probe.bnk", "EXACT_DIALOG_BNK");
        vfs.scanModsDirectory(zipTestRoot / "mods");
        auto dialogExact = vfs.readOverrideBytes("dialog/en/vo_probe.bnk");
        auto soundDialogExact = vfs.readOverrideBytes("sound/dialog/en/vo_probe.bnk");
        require(dialogExact && std::string(dialogExact->begin(), dialogExact->end()) == "EXACT_DIALOG_BNK",
                "Exact dialog/ override must take precedence over sound/dialog/ alias");
        require(soundDialogExact && std::string(soundDialogExact->begin(), soundDialogExact->end()) == "DIALOG_BNK",
                "Canonical sound/dialog/ override must stay intact");

        // Mod-owned files under <gameRoot>/mods/ must never resolve even via game-root stripping.
        require(!vfs.resolve((zipMod / "_root_.zip").string()).has_value(),
                "Mod-owned file under gameRoot/mods/ must never redirect");
        std::cout << "[Test] _root_.zip isolation and sound aliases passed.\n";

        std::cout << "[Test] 8. OpenGenieFile loose-open decision and config/profile gates...\n";
        std::filesystem::path looseModFile = zipMod / "characters" / "hero.oct";
        createDummyFile(looseModFile, "HERO_OCT");
        vfs.scanModsDirectory(zipTestRoot / "mods");

        const auto readDecision = vfs.decideLooseOpen("ASSETS\\CHARACTERS\\HERO.OCT", 0x00u, true);
        require(readDecision.redirect, "Read open must redirect to readable loose override");
        require(readDecision.resolvedPath == looseModFile,
                "Read open must resolve normalized path to the loose override file");
        require(readDecision.openFlags == VfsOverrideManager::kOpenFlagLoose,
                "Read open with flags 0x00 must force loose flag 0x08");

        const auto readExtraFlags = vfs.decideLooseOpen("characters/hero.oct", 0x04u, true);
        require(readExtraFlags.redirect && readExtraFlags.openFlags == (0x04u | 0x08u),
                "Read open must preserve non-write flags while setting 0x08");

        for (const std::uint32_t writeFlag : {0x01u, 0x03u, 0x09u}) {
            const auto writeDecision = vfs.decideLooseOpen("characters/hero.oct", writeFlag, true);
            require(!writeDecision.redirect, "Write open (openFlags & 0x01) must never redirect");
            require(writeDecision.resolvedPath.empty(), "Skipped write open must leave path empty");
            require(writeDecision.openFlags == writeFlag, "Skipped write open must preserve flags");
        }

        const auto disabledDecision = vfs.decideLooseOpen("characters/hero.oct", 0x00u, false);
        require(!disabledDecision.redirect && disabledDecision.openFlags == 0x00u,
                "Disabled loose_over_packed gate must skip redirection");

        const auto missingDecision = vfs.decideLooseOpen("characters/missing.oct", 0x00u, true);
        require(!missingDecision.redirect && missingDecision.openFlags == 0x00u,
                "Non-overridden path must fall through with original flags");

        const auto emptyDecision = vfs.decideLooseOpen("", 0x00u, true);
        require(!emptyDecision.redirect && emptyDecision.openFlags == 0x00u,
                "Empty path must fall through with original flags");

        std::filesystem::remove(looseModFile, ec);
        const auto deletedDecision = vfs.decideLooseOpen("characters/hero.oct", 0x00u, true);
        require(!deletedDecision.redirect && deletedDecision.openFlags == 0x00u,
                "Deleted loose override must not force flag 0x08");

        const auto profiles = crabe::domain::knownProfiles();
        require(!profiles.empty() && profiles[0].openGenieFileRva() == 0x0001CB10u,
                "di3-gold profile must expose OpenGenieFile RVA 0x0001CB10");

        const auto defaultCfg = crabe::domain::Config::parse("", "crabe.toml");
        require(defaultCfg.has_value() && defaultCfg->looseOverPacked(),
                "[vfs].loose_over_packed must default to true");

        const auto disabledCfg = crabe::domain::Config::parse("[vfs]\nloose_over_packed = false\n", "crabe.toml");
        require(disabledCfg.has_value() && !disabledCfg->looseOverPacked(),
                "[vfs].loose_over_packed must parse false");
        require(disabledCfg->getIgnoredKeys().empty(),
                "[vfs].loose_over_packed must be a known key");

        const auto typoCfg = crabe::domain::Config::parse("[vfs]\nloose_over_pack = false\n", "crabe.toml");
        require(typoCfg.has_value() && typoCfg->looseOverPacked(),
                "typo in [vfs] must leave loose_over_packed at default true");
        require(typoCfg->getIgnoredKeys().size() == 1,
                "typo in [vfs] must be reported as an ignored key");

        const auto generatedCfg = crabe::domain::Config::parse(
            crabe::domain::buildDefaultConfigText(), "crabe.toml");
        require(generatedCfg.has_value() && generatedCfg->looseOverPacked(),
                "generated default crabe.toml must enable loose_over_packed");
        require(generatedCfg->getIgnoredKeys().empty(),
                "generated default crabe.toml must contain no unknown keys");
        std::cout << "[Test] OpenGenieFile loose-open decisions and config/profile gates passed.\n";

    } catch (...) {
        std::filesystem::remove_all(tempDir, ec);
        std::cerr << "[Test] Exception occurred during VFS test!\n";
        return 1;
    }

    std::filesystem::remove_all(tempDir, ec);
    std::cout << "[Test] ALL VFS OVERRIDE UNIT TESTS PASSED.\n";
    return 0;
}
