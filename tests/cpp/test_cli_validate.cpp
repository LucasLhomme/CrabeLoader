/*
** CrabeLoader
** File description:
** Unit tests for planModEntry and crabe-cli validate with Lua, .asi, VFS, and empty mods.
** Ensures .asi-only and VFS-only mods pass validation while empty folders still fail.
** Runs offline in a temporary directory without touching any game installation.
**
** Authors: @LucasLhomme
*/

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "cli/validate_command.hpp"
#include "domain/mod_entry.hpp"
#include "domain/mod_manifest.hpp"
#include "third_party/json.hpp"

namespace {

namespace fs = std::filesystem;

void require(bool condition, const char* message)
{
    if (!condition) {
        std::cerr << "[FAILED] " << message << std::endl;
        std::exit(1);
    }
}

void writeFile(const fs::path& path, const std::string& content = "data")
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
}

const std::string kMinimalManifest = R"({"manifestVersion":1,"id":"test.mod","version":"1.0.0"})";

} // namespace

int main()
{
    using crabe::cli::Severity;
    using crabe::cli::ValidateReport;
    using crabe::cli::runValidate;
    using crabe::cli::validateMod;
    using crabe::domain::ModEntryPlan;
    using crabe::domain::ModManifest;
    using crabe::domain::planModEntry;

    const fs::path root = fs::temp_directory_path() /
        ("crabe_cli_validate_test_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    fs::create_directories(root, ec);

    try {
        // 1. ASI-only mod with mod.json (top-level .asi) -> valid
        {
            const fs::path dir = root / "asi_only_manifest";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "plugin_a.asi", "stub");

            const ModManifest manifest(dir / "mod.json");
            const ModEntryPlan plan = planModEntry(dir, dir.filename().string(), manifest);
            require(!plan.isEmpty(), "ASI-only mod must not be empty");
            require(plan.isContentOnly(), "ASI-only mod must be content-only");
            require(plan.asiPlugins.size() == 1, "ASI-only mod must detect 1 .asi plugin");
            require(plan.vfsOverrideCount == 0, "ASI-only mod must not count .asi as VFS override");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 0, "ASI-only mod with mod.json must exit 0");
            require(report.contentOnly, "ASI-only report must set contentOnly");
            require(report.asiPlugins.size() == 1, "ASI-only report must list 1 plugin");
            require(report.findings.empty(), "ASI-only mod must have no findings");
        }

        // 2. ASI-only mod without mod.json (uppercase .ASI) -> valid
        {
            const fs::path dir = root / "asi_only_bare";
            writeFile(dir / "UPPER.ASI", "stub");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 0, "Bare uppercase .ASI mod must exit 0");
            require(report.asiPlugins.size() == 1, "Bare uppercase .ASI mod must list 1 plugin");
            require(report.contentOnly, "Bare uppercase .ASI mod must be content-only");
        }

        // 3. .asi inside plugins/ subfolder is NOT loaded by runtime asi_plugins -> still empty
        {
            const fs::path dir = root / "asi_in_plugins_subdir";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "plugins" / "nested.asi", "stub");

            const ModManifest manifest(dir / "mod.json");
            const ModEntryPlan plan = planModEntry(dir, dir.filename().string(), manifest);
            require(plan.asiPlugins.empty(), "Nested plugins/*.asi must not be detected as mod plugin");
            require(plan.vfsOverrideCount == 0, "Nested .asi must not be counted as VFS override");
            require(plan.isEmpty(), "Mod with only plugins/*.asi must be empty");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 1, "Mod with only plugins/*.asi must report error");
        }

        // 4. VFS-only mod with mod.json (textures/*.tbody) -> valid
        {
            const fs::path dir = root / "vfs_only_textures";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "textures" / "eb09ed7830de9976.tbody", "tbody");

            const ModManifest manifest(dir / "mod.json");
            const ModEntryPlan plan = planModEntry(dir, dir.filename().string(), manifest);
            require(!plan.isEmpty(), "VFS-only textures mod must not be empty");
            require(plan.isContentOnly(), "VFS-only textures mod must be content-only");
            require(plan.asiPlugins.empty(), "VFS-only textures mod must have 0 .asi plugins");
            require(plan.vfsOverrideCount == 1, "VFS-only textures mod must count 1 override");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 0, "VFS-only textures mod must exit 0");
            require(report.contentOnly, "VFS-only textures report must set contentOnly");
            require(report.vfsOverrideCount == 1, "VFS-only textures report must record 1 override");
            require(report.findings.empty(), "VFS-only textures mod must have no findings");
        }

        // 5. VFS-only mod with assets/ subtree and mod.json -> valid
        {
            const fs::path dir = root / "vfs_only_assets";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "assets" / "ui" / "icons" / "hud_icon.mtb", "BNDL");
            writeFile(dir / "assets" / "characters" / "hero.oct", "oct");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 0, "VFS-only assets/ mod must exit 0");
            require(report.vfsOverrideCount == 2, "VFS-only assets/ mod must count 2 overrides");
            require(report.contentOnly, "VFS-only assets/ mod must be content-only");
        }

        // 6. VFS-only mod without mod.json -> valid
        {
            const fs::path dir = root / "vfs_only_bare";
            writeFile(dir / "ui" / "screens" / "hud.tx", "tx");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 0, "Bare VFS-only mod must exit 0");
            require(report.vfsOverrideCount == 1, "Bare VFS-only mod must count 1 override");
        }

        // 7. Hybrid mod with main.lua + .asi + VFS override -> valid, not content-only
        {
            const fs::path dir = root / "hybrid_mod";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "main.lua", "return true");
            writeFile(dir / "ext.asi", "stub");
            writeFile(dir / "textures" / "a.tbody", "tbody");

            const ModManifest manifest(dir / "mod.json");
            const ModEntryPlan plan = planModEntry(dir, dir.filename().string(), manifest);
            require(plan.entryScriptExists, "Hybrid mod must find main.lua");
            require(!plan.isContentOnly(), "Hybrid mod must not be content-only");
            require(plan.asiPlugins.size() == 1, "Hybrid mod must still detect .asi plugin");
            require(plan.vfsOverrideCount == 1, "Hybrid mod must still count VFS override");
        }

        // 8. Truly empty mod with mod.json only -> still reports Severity::Error
        {
            const fs::path dir = root / "empty_with_manifest";
            writeFile(dir / "mod.json", kMinimalManifest);

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 1, "Empty mod with mod.json must exit 1");
            require(!report.findings.empty() && report.findings[0].severity == Severity::Error,
                    "Empty mod with mod.json must emit Severity::Error");
        }

        // 9. Mod with mod.json + nested Lua module only -> still reports Severity::Error
        {
            const fs::path dir = root / "nested_lua_only";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "lib" / "helper.lua", "return {}");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 1, "Nested-Lua-only mod must exit 1");
            require(!report.findings.empty() && report.findings[0].severity == Severity::Error,
                    "Nested-Lua-only mod must emit Severity::Error");
        }

        // 10. Truly empty folder without mod.json -> still reports warning (exit 2)
        {
            const fs::path dir = root / "empty_bare";
            fs::create_directories(dir, ec);

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 2, "Empty bare mod folder must exit 2");
            require(!report.findings.empty() && report.findings[0].severity == Severity::Warning,
                    "Empty bare mod folder must emit Severity::Warning");
        }

        // 11. JSON output includes asiPlugins and vfsOverrideCount
        {
            const fs::path dir = root / "json_check";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "helper.asi", "stub");
            writeFile(dir / "textures" / "t.tbody", "tbody");

            std::ostringstream out;
            std::ostringstream err;
            const std::vector<std::string> args = { dir.string(), "--json" };
            const int rc = runValidate(args, out, err);
            require(rc == 0, "runValidate --json must exit 0 for ASI+VFS mod");

            const nlohmann::json json = nlohmann::json::parse(out.str());
            require(json.at("ok").get<bool>(), "JSON ok must be true");
            require(json.at("contentOnly").get<bool>(), "JSON contentOnly must be true");
            require(json.at("asiPlugins").size() == 1, "JSON asiPlugins must have 1 entry");
            require(json.at("asiPlugins")[0] == "helper.asi", "JSON asiPlugins entry mismatch");
            require(json.at("vfsOverrideCount").get<std::size_t>() == 1,
                    "JSON vfsOverrideCount must be 1");
        }
    } catch (...) {
        fs::remove_all(root, ec);
        std::cerr << "[FAILED] Unexpected exception in test_cli_validate\n";
        return 1;
    }

    fs::remove_all(root, ec);
    std::cout << "[Test] ALL CLI VALIDATE UNIT TESTS PASSED.\n";
    return 0;
}
