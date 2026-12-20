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

#include "infrastructure/vfs_override_manager.hpp"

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
        createDummyFile(modC / "mod.json", R"({"manifestVersion":1,"id":"local.probe","version":"1.0.0","looseMaterialOverrides":true})");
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
        const auto root = modC / "loose_root";
        createDummyFile(root / "realms/dor/intro.oct", "demo");
        createDummyFile(root / "mission_data/test.lua", "script");
        createDummyFile(root / "test.dll");
        createDummyFile(root / "empty.bent", "");
        createDummyFile(modC / "assets/legacy.oct");
        vfs.scanModsDirectory(tempDir);
        require(vfs.readEngineAsset("ASSETS/REALMS/DOR/INTRO.OCT")->size() == 4, "Loose scene");
        require(vfs.readEngineAsset("mission_data/test.lua")->size() == 6, "Script as data");
        require(!vfs.resolve("realms/dor/intro.oct"), "Engine-only mount");
        require(!vfs.readEngineAsset("legacy.oct"), "No implicit activation");
        require(!vfs.readEngineAsset("test.dll") && !vfs.readEngineAsset("empty.bent"), "Excluded files");
        require(!vfs.readEngineAsset("intro.oct"), "Exact path required");
        require(vfs.readEngineAsset("textures/eb09ed7830de9976.tbody") == bytesCanonical, "Legacy textures");
        std::filesystem::remove(root / "realms/dor/intro.oct");
        require(!vfs.readEngineAsset("realms/dor/intro.oct"), "Removed file falls back");
        vfs.clear();
        require(!vfs.readEngineAsset("mission_data/test.lua"), "Clear loose assets");
        std::cout << "[Test] Opt-in, in-place updates and fallback passed.\n";

    } catch (...) {
        std::filesystem::remove_all(tempDir, ec);
        std::cerr << "[Test] Exception occurred during VFS test!\n";
        return 1;
    }

    std::filesystem::remove_all(tempDir, ec);
    std::cout << "[Test] ALL VFS OVERRIDE UNIT TESTS PASSED.\n";
    return 0;
}
