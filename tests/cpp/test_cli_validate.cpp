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
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "cli/validate_command.hpp"
#include "domain/mods/mod_entry.hpp"
#include "domain/mods/mod_manifest.hpp"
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

void writeU16(std::string& buf, std::size_t at, std::uint16_t value)
{
    buf[at] = static_cast<char>(value & 0xFF);
    buf[at + 1] = static_cast<char>((value >> 8) & 0xFF);
}

void writeU32(std::string& buf, std::size_t at, std::uint32_t value)
{
    writeU16(buf, at, static_cast<std::uint16_t>(value & 0xFFFF));
    writeU16(buf, at + 2, static_cast<std::uint16_t>((value >> 16) & 0xFFFF));
}

// Builds a minimal PE32/PE32+ image with an optional .edata section mapped at a distinct RVA.
std::string buildSyntheticPe(std::uint16_t machine,
                             std::uint16_t characteristics,
                             const std::vector<std::string_view>& exportNames,
                             std::uint16_t optionalMagic = 0x010B)
{
    constexpr std::size_t kPeOffset = 0x40;
    constexpr std::size_t kOptOffset = kPeOffset + 24;
    constexpr std::size_t kOptSize = 112;
    constexpr std::size_t kSecOffset = kOptOffset + kOptSize;
    constexpr std::size_t kHeaderSize = 0x200;
    constexpr std::uint32_t kEdataRva = 0x1000;
    constexpr std::size_t kEdataRaw = 0x200;
    constexpr std::size_t kExportDirSize = 40;

    const bool hasExports = !exportNames.empty();
    const std::uint32_t count = static_cast<std::uint32_t>(exportNames.size());

    std::size_t functionsRel = kExportDirSize;
    std::size_t namesRel = functionsRel + count * 4;
    std::size_t ordinalsRel = namesRel + count * 4;
    std::size_t stringsRel = ordinalsRel + count * 2;
    std::size_t edataSize = stringsRel;
    for (const std::string_view name : exportNames)
        edataSize += name.size() + 1;

    const std::size_t totalSize = hasExports ? (kEdataRaw + edataSize) : kHeaderSize;
    std::string buf(totalSize, '\0');

    buf[0] = 'M';
    buf[1] = 'Z';
    writeU32(buf, 0x3C, static_cast<std::uint32_t>(kPeOffset));

    buf[kPeOffset] = 'P';
    buf[kPeOffset + 1] = 'E';
    writeU16(buf, kPeOffset + 4, machine);
    writeU16(buf, kPeOffset + 6, hasExports ? 1 : 0);
    writeU16(buf, kPeOffset + 20, static_cast<std::uint16_t>(kOptSize));
    writeU16(buf, kPeOffset + 22, characteristics);

    writeU16(buf, kOptOffset, optionalMagic);
    writeU32(buf, kOptOffset + 60, static_cast<std::uint32_t>(kHeaderSize));
    writeU32(buf, kOptOffset + 92, 1);

    if (hasExports) {
        writeU32(buf, kOptOffset + 96, kEdataRva);
        writeU32(buf, kOptOffset + 100, static_cast<std::uint32_t>(edataSize));

        buf[kSecOffset] = '.';
        buf[kSecOffset + 1] = 'e';
        buf[kSecOffset + 2] = 'd';
        buf[kSecOffset + 3] = 'a';
        buf[kSecOffset + 4] = 't';
        buf[kSecOffset + 5] = 'a';
        writeU32(buf, kSecOffset + 8, static_cast<std::uint32_t>(edataSize));
        writeU32(buf, kSecOffset + 12, kEdataRva);
        writeU32(buf, kSecOffset + 16, static_cast<std::uint32_t>(edataSize));
        writeU32(buf, kSecOffset + 20, static_cast<std::uint32_t>(kEdataRaw));

        writeU32(buf, kEdataRaw + 20, count);
        writeU32(buf, kEdataRaw + 24, count);
        writeU32(buf, kEdataRaw + 28, kEdataRva + static_cast<std::uint32_t>(functionsRel));
        writeU32(buf, kEdataRaw + 32, kEdataRva + static_cast<std::uint32_t>(namesRel));
        writeU32(buf, kEdataRaw + 36, kEdataRva + static_cast<std::uint32_t>(ordinalsRel));

        std::size_t cursor = stringsRel;
        for (std::uint32_t i = 0; i < count; ++i) {
            writeU32(buf, kEdataRaw + functionsRel + i * 4, 0x2000 + i * 16);
            writeU32(buf, kEdataRaw + namesRel + i * 4, kEdataRva + static_cast<std::uint32_t>(cursor));
            writeU16(buf, kEdataRaw + ordinalsRel + i * 2, static_cast<std::uint16_t>(i));

            const std::string_view name = exportNames[i];
            for (std::size_t j = 0; j < name.size(); ++j)
                buf[kEdataRaw + cursor + j] = name[j];
            cursor += name.size() + 1;
        }
    }

    return buf;
}

std::string buildValidPluginPe(const std::vector<std::string_view>& exportNames = { "CrabePluginInit" })
{
    return buildSyntheticPe(0x014C, 0x2102, exportNames);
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
            writeFile(dir / "plugin_a.asi", buildValidPluginPe());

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
            writeFile(dir / "UPPER.ASI", buildValidPluginPe());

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
            writeFile(dir / "ext.asi", buildValidPluginPe());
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
            writeFile(dir / "helper.asi", buildValidPluginPe());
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

        // 12. Invalid / non-PE32 .asi -> Severity::Error (exit 1)
        {
            const fs::path dir = root / "invalid_asi_text";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "broken.asi", "not a dll");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 1, "Non-PE32 .asi must exit 1");
            require(!report.findings.empty() && report.findings[0].severity == Severity::Error,
                    "Non-PE32 .asi must emit Severity::Error");
            require(report.findings[0].message.find("broken.asi") != std::string::npos,
                    "Non-PE32 .asi error must name the plugin file");
        }

        // 13. 64-bit DLL .asi -> Severity::Error (exit 1)
        {
            const fs::path dir = root / "invalid_asi_x64";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "win64.asi", buildSyntheticPe(0x8664, 0x2022, { "CrabePluginInit" }, 0x020B));

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 1, "64-bit .asi must exit 1");
            require(!report.findings.empty() && report.findings[0].severity == Severity::Error,
                    "64-bit .asi must emit Severity::Error");
        }

        // 14. Valid PE32 .asi missing CrabePluginInit -> Severity::Warning (exit 2, still valid)
        {
            const fs::path dir = root / "legacy_asi_no_init";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "legacy.asi", buildValidPluginPe({ "OtherExport" }));

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 2, "Legacy PE32 .asi without CrabePluginInit must exit 2");
            require(report.findings.size() == 1 && report.findings[0].severity == Severity::Warning,
                    "Legacy PE32 .asi must emit a single Severity::Warning");
            require(report.findings[0].message.find("CrabePluginInit") != std::string::npos,
                    "Legacy .asi warning must mention CrabePluginInit");
        }

        // 15. Valid PE32 .asi with no export table at all -> Severity::Warning (exit 2)
        {
            const fs::path dir = root / "legacy_asi_no_exports";
            writeFile(dir / "no_exports.asi", buildValidPluginPe({}));

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 2, "Bare mod with PE32 .asi lacking exports must exit 2");
            require(report.findings.size() == 1 && report.findings[0].severity == Severity::Warning,
                    "PE32 .asi lacking exports must emit Severity::Warning");
        }

        // 16. Valid PE32 .asi with truncated export directory -> safe Warning (no crash/UB)
        {
            const fs::path dir = root / "truncated_export_asi";
            writeFile(dir / "mod.json", kMinimalManifest);
            std::string truncated = buildValidPluginPe({ "CrabePluginInit" });
            truncated.resize(0x208);
            writeFile(dir / "trunc.asi", truncated);

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 2, "Truncated export table PE32 .asi must exit 2 safely");
            require(report.findings.size() == 1 && report.findings[0].severity == Severity::Warning,
                    "Truncated export table PE32 .asi must emit Severity::Warning");
        }

        // 17. Valid ASCII .ini -> clean (exit 0)
        {
            const fs::path dir = root / "ascii_ini_ok";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "settings.ini", "[general]\ntitle=Hello World\n");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 0, "ASCII .ini mod must exit 0");
            require(report.findings.empty(), "ASCII .ini mod must have no findings");
        }

        // 18. UTF-8 non-ASCII .ini -> Severity::Warning naming file and line number (exit 2)
        {
            const fs::path dir = root / "utf8_ini_warn";
            writeFile(dir / "mod.json", kMinimalManifest);
            writeFile(dir / "config" / "labels.ini", "[ui]\nname=Caf\xC3\xA9\n");

            const ValidateReport report = validateMod(dir);
            require(report.exitCode() == 2, "UTF-8 non-ASCII .ini mod must exit 2");
            require(report.findings.size() == 1 && report.findings[0].severity == Severity::Warning,
                    "UTF-8 non-ASCII .ini mod must emit a single Severity::Warning");
            require(report.findings[0].line == 2, "UTF-8 non-ASCII .ini warning must report line 2");
            require(report.findings[0].column == 9, "UTF-8 non-ASCII .ini warning must report column 9");
            require(report.findings[0].message.find("config/labels.ini") != std::string::npos,
                    "UTF-8 non-ASCII .ini warning must name the relative file path");
            require(report.findings[0].message.find("line 2") != std::string::npos,
                    "UTF-8 non-ASCII .ini warning must mention line 2");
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
