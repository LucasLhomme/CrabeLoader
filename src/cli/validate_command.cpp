/*
** CrabeLoader
** File description:
** Implements validate: the on-disk checks a parsed manifest cannot make on its own.
** What a folder would run is domain/mod_entry.hpp's answer, the same one the loader acts on.
** Re-checks no schema rule; ModManifest::parse already refused anything malformed.
**
** Authors: @LucasLhomme
*/

#include "cli/validate_command.hpp"

#include "domain/runtime/asi_plugins.hpp"
#include "domain/mods/mod_entry.hpp"
#include "domain/mods/mod_id.hpp"
#include "domain/mods/mod_manifest.hpp"
#include "sdk/crabe_plugin.h"
#include "third_party/json.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <format>
#include <fstream>
#include <optional>
#include <string_view>
#include <system_error>

namespace crabe::cli {

    namespace {

        constexpr std::size_t kPeHeaderReadBytes = 4096;
        constexpr std::uintmax_t kMaxAsiFileBytes = 64ull * 1024 * 1024;
        constexpr std::uintmax_t kMaxIniFileBytes = 16ull * 1024 * 1024;
        constexpr std::string_view kPluginInitSymbol = CRABE_PLUGIN_INIT_SYMBOL;

        // Converts a path to UTF-8 text without throwing on unusual filenames.
        [[nodiscard]] std::string utf8(const std::filesystem::path& path)
        {
            const std::u8string text = path.u8string();
            return std::string(text.begin(), text.end());
        }

        // Lowercases ASCII letters for case-insensitive extension and sort comparisons.
        [[nodiscard]] std::string lowercase(std::string_view text)
        {
            std::string out(text);
            std::ranges::transform(out, out.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return out;
        }

        // Reads up to maxBytes from a binary file; returns nullopt if it cannot be opened or read.
        [[nodiscard]] std::optional<std::vector<std::byte>> readBinaryFile(const std::filesystem::path& path,
                                                                           std::size_t maxBytes)
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
                return std::nullopt;

            std::vector<std::byte> bytes(maxBytes);
            if (maxBytes > 0) {
                stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(maxBytes));
                if (stream.bad())
                    return std::nullopt;
                bytes.resize(static_cast<std::size_t>(stream.gcount()));
            }
            return bytes;
        }

        // Checks every top-level .asi binary for valid Win32 PE32 format and the optional CrabePluginInit export.
        void validateAsiPlugins(const std::vector<std::filesystem::path>& asiPlugins,
                                std::vector<ValidateFinding>& findings)
        {
            for (const std::filesystem::path& plugin : asiPlugins) {
                const std::string name = utf8(plugin.filename());
                std::error_code sizeEc;
                const std::uintmax_t fileSize = std::filesystem::file_size(plugin, sizeEc);
                if (sizeEc) {
                    findings.push_back(ValidateFinding{
                        Severity::Error,
                        std::format(".asi plugin '{}' could not be inspected", name) });
                    continue;
                }

                const bool truncatedForExport = fileSize > kMaxAsiFileBytes;
                const std::size_t readLimit = truncatedForExport
                    ? kPeHeaderReadBytes
                    : static_cast<std::size_t>(fileSize);
                const std::optional<std::vector<std::byte>> bytes = readBinaryFile(plugin, readLimit);
                if (!bytes) {
                    findings.push_back(ValidateFinding{
                        Severity::Error,
                        std::format(".asi plugin '{}' could not be read", name) });
                    continue;
                }

                const crabe::domain::PluginBinary kind = crabe::domain::classifyPluginBinary(*bytes);
                if (kind != crabe::domain::PluginBinary::Win32Dll) {
                    findings.push_back(ValidateFinding{
                        Severity::Error,
                        std::format(".asi plugin '{}' is invalid: {}",
                                    name, crabe::domain::pluginBinaryProblem(kind)) });
                    continue;
                }

                if (truncatedForExport) {
                    findings.push_back(ValidateFinding{
                        Severity::Warning,
                        std::format(".asi plugin '{}' exceeds 64 MiB; export table check for '{}' was skipped",
                                    name, kPluginInitSymbol) });
                    continue;
                }

                if (!crabe::domain::pe32ExportsSymbol(*bytes, kPluginInitSymbol)) {
                    findings.push_back(ValidateFinding{
                        Severity::Warning,
                        std::format(".asi plugin '{}' does not export '{}'; it will load as a legacy ASI plugin",
                                    name, kPluginInitSymbol) });
                }
            }
        }

        // Checks all .ini files under modDir for non-ASCII bytes that GetPrivateProfileStringA corrupts.
        void validateIniEncoding(const std::filesystem::path& modDir,
                                 std::vector<ValidateFinding>& findings)
        {
            std::vector<std::filesystem::path> iniFiles;
            std::error_code iterEc;
            for (std::filesystem::recursive_directory_iterator it(modDir, iterEc), end;
                 !iterEc && it != end; it.increment(iterEc)) {
                std::error_code typeEc;
                if (it->is_regular_file(typeEc) && lowercase(utf8(it->path().extension())) == ".ini")
                    iniFiles.push_back(it->path());
            }

            std::ranges::sort(iniFiles, {}, [&](const std::filesystem::path& file) {
                std::error_code relEc;
                const std::filesystem::path rel = std::filesystem::relative(file, modDir, relEc);
                return lowercase(utf8(relEc ? file.filename() : rel.generic_string()));
            });

            for (const std::filesystem::path& iniPath : iniFiles) {
                std::error_code relEc;
                const std::filesystem::path rel = std::filesystem::relative(iniPath, modDir, relEc);
                const std::string displayName = relEc ? utf8(iniPath.filename()) : rel.generic_string();

                std::error_code sizeEc;
                const std::uintmax_t fileSize = std::filesystem::file_size(iniPath, sizeEc);
                if (sizeEc || fileSize > kMaxIniFileBytes) {
                    findings.push_back(ValidateFinding{
                        Severity::Warning,
                        std::format(".ini file '{}' could not be scanned for ASCII encoding", displayName) });
                    continue;
                }

                std::ifstream stream(iniPath, std::ios::binary);
                if (!stream) {
                    findings.push_back(ValidateFinding{
                        Severity::Warning,
                        std::format(".ini file '{}' could not be read", displayName) });
                    continue;
                }

                std::string lineText;
                std::size_t lineNumber = 0;
                while (std::getline(stream, lineText)) {
                    ++lineNumber;
                    bool found = false;
                    for (std::size_t col = 0; col < lineText.size(); ++col) {
                        const unsigned char byte = static_cast<unsigned char>(lineText[col]);
                        if (byte >= 0x80) {
                            findings.push_back(ValidateFinding{
                                Severity::Warning,
                                std::format(".ini file '{}' contains non-ASCII byte 0x{:02X} on line {}; "
                                            "GetPrivateProfileStringA may corrupt UTF-8 characters",
                                            displayName, byte, lineNumber),
                                lineNumber,
                                col + 1 });
                            found = true;
                            break;
                        }
                    }
                    if (found)
                        break;
                }
            }
        }

        // Formats a list of ignored JSON keys into a comma-separated string.
        [[nodiscard]] std::string joinIgnoredKeys(const std::vector<std::string>& keys)
        {
            std::string out;
            for (const std::string& key : keys) {
                if (!out.empty())
                    out += ", ";
                out += key;
            }
            return out;
        }

        // Validates the manifest and folder structure, recording errors and warnings.
        [[nodiscard]] ValidateReport validateManifest(const std::filesystem::path& manifestPath,
                                                       const std::filesystem::path& modDir)
        {
            ValidateReport report;
            report.target = modDir;

            const crabe::domain::ModManifest manifest(manifestPath);
            report.hasManifest = !manifest.isAbsent();

            if (manifest.isMalformed()) {
                const crabe::domain::ManifestDiagnostic& diagnostic = *manifest.diagnostic();
                report.findings.push_back(
                    ValidateFinding{ Severity::Error, diagnostic.what(), diagnostic.line, diagnostic.column });
                return report;
            }

            const std::string modName = modDir.filename().string();

            if (manifest.isValid() && !manifest.getId().empty()) {
                report.id = manifest.getId();
            } else {
                report.id = crabe::domain::synthesiseModId(modName);
                report.idSynthesised = true;
                if (manifest.isValid()) {
                    report.findings.push_back(ValidateFinding{
                        Severity::Warning,
                        std::format("manifestVersion {} declares no \"id\"; the loader will call "
                                    "this mod \"{}\" -- give it an explicit id if anything should "
                                    "be able to depend on it by name",
                                    manifest.getManifestVersion(), report.id) });
                }
            }

            if (manifest.isValid()) {
                report.version = manifest.getVersion();
                if (!manifest.getVersion().empty() && !manifest.getSemVer().has_value()) {
                    report.findings.push_back(ValidateFinding{
                        Severity::Warning,
                        std::format("\"version\": \"{}\" is not a valid semantic version -- "
                                    "manifestVersion 0 tolerates this, but the resolver cannot "
                                    "compare it against any dependency's version range",
                                    manifest.getVersion()) });
                }

                if (!manifest.getIgnoredKeys().empty()) {
                    report.findings.push_back(ValidateFinding{
                        Severity::Warning,
                        std::format("mod.json has keys this loader does not read: {}",
                                    joinIgnoredKeys(manifest.getIgnoredKeys())) });
                }
            }

            const crabe::domain::ModEntryPlan plan =
                crabe::domain::planModEntry(modDir, modName, manifest);
            report.entryScript = plan.entryScript;
            report.entryScriptExists = !plan.isEmpty();
            report.contentDirectories = plan.contentDirectories;
            report.asiPlugins = plan.asiPlugins;
            report.vfsOverrideCount = plan.vfsOverrideCount;
            report.contentOnly = plan.isContentOnly();
            if (plan.isEmpty()) {
                report.findings.push_back(ValidateFinding{
                    Severity::Error,
                    std::format("entry script '{}' does not exist, and '{}' holds no .lua file, "
                                ".asi plugin, or VFS override asset either",
                                plan.entryScript.string(), modDir.string()) });
            }

            validateAsiPlugins(report.asiPlugins, report.findings);
            validateIniEncoding(modDir, report.findings);

            return report;
        }

        // Converts a validation report into JSON format.
        [[nodiscard]] nlohmann::json toJson(const ValidateReport& report)
        {
            nlohmann::json findings = nlohmann::json::array();
            for (const ValidateFinding& finding : report.findings) {
                findings.push_back({
                    { "severity", finding.severity == Severity::Error ? "error" : "warning" },
                    { "message", finding.message },
                    { "line", finding.line },
                    { "column", finding.column },
                });
            }

            nlohmann::json asiPluginNames = nlohmann::json::array();
            for (const std::filesystem::path& plugin : report.asiPlugins)
                asiPluginNames.push_back(plugin.filename().generic_string());

            return nlohmann::json{
                { "target", report.target.generic_string() },
                { "hasManifest", report.hasManifest },
                { "id", report.id },
                { "idSynthesised", report.idSynthesised },
                { "version", report.version },
                { "entryScript", report.entryScript.generic_string() },
                { "entryScriptExists", report.entryScriptExists },
                { "contentDirectories", report.contentDirectories },
                { "asiPlugins", asiPluginNames },
                { "vfsOverrideCount", report.vfsOverrideCount },
                { "contentOnly", report.contentOnly },
                { "exitCode", report.exitCode() },
                { "ok", report.exitCode() == 0 },
                { "findings", findings },
            };
        }

    } // namespace

    // Validates a mod folder, manifest file, or standalone script.
    ValidateReport validateMod(const std::filesystem::path& path)
    {
        std::error_code ec;
        const bool isDirectory = std::filesystem::is_directory(path, ec);
        const bool isFile = std::filesystem::is_regular_file(path, ec);

        if (!isDirectory && !isFile) {
            ValidateReport report;
            report.target = path;
            report.findings.push_back(
                ValidateFinding{ Severity::Error, std::format("'{}' does not exist", path.string()) });
            return report;
        }

        if (isFile) {
            if (path.extension() == ".json")
                return validateManifest(path, path.parent_path());

            ValidateReport report;
            report.target = path;
            report.hasManifest = false;
            report.entryScript = path;
            report.entryScriptExists = true;
            report.id = crabe::domain::synthesiseModId(path.stem().string());
            report.idSynthesised = true;
            if (std::filesystem::is_empty(path, ec)) {
                report.findings.push_back(
                    ValidateFinding{ Severity::Warning,
                                     std::format("'{}' is empty; nothing will run", path.string()) });
            }
            return report;
        }

        const std::filesystem::path manifestPath = path / "mod.json";
        if (!std::filesystem::exists(manifestPath, ec)) {
            ValidateReport report;
            report.target = path;
            report.hasManifest = false;
            report.id = crabe::domain::synthesiseModId(path.filename().string());
            report.idSynthesised = true;

            const crabe::domain::ModEntryPlan plan = crabe::domain::planModEntry(
                path, path.filename().string(), crabe::domain::ModManifest{});
            report.entryScript = plan.entryScript;
            report.entryScriptExists = !plan.isEmpty();
            report.contentDirectories = plan.contentDirectories;
            report.asiPlugins = plan.asiPlugins;
            report.vfsOverrideCount = plan.vfsOverrideCount;
            report.contentOnly = plan.isContentOnly();
            if (plan.isEmpty()) {
                report.findings.push_back(ValidateFinding{
                    Severity::Warning,
                    "no mod.json, no .lua file or .asi plugin directly inside this folder, and "
                    "no characters/, skilltrees/, or VFS override assets either; nothing will "
                    "load" });
            }

            validateAsiPlugins(report.asiPlugins, report.findings);
            validateIniEncoding(path, report.findings);

            return report;
        }

        return validateManifest(manifestPath, path);
    }

    // Returns 0 if clean, 1 on errors, or 2 on warnings only.
    int ValidateReport::exitCode() const noexcept
    {
        bool hasError = false;
        bool hasWarning = false;
        for (const ValidateFinding& finding : findings) {
            if (finding.severity == Severity::Error)
                hasError = true;
            else
                hasWarning = true;
        }
        if (hasError)
            return 1;
        if (hasWarning)
            return 2;
        return 0;
    }

    // Formats and prints the validate report to the given stream.
    void printHuman(const ValidateReport& report, std::ostream& out)
    {
        out << "validate: " << report.target.string() << "\n";
        if (report.hasManifest) {
            out << "  id:      " << report.id << (report.idSynthesised ? " (synthesised)" : "") << "\n";
            if (!report.version.empty())
                out << "  version: " << report.version << "\n";
        } else {
            out << "  id:      " << report.id << " (no mod.json; the loader synthesises this)\n";
        }
        if (!report.contentDirectories.empty()) {
            std::string joined;
            for (const std::string& dir : report.contentDirectories) {
                if (!joined.empty())
                    joined += ", ";
                joined += dir;
            }
            out << "  content: " << joined << "/ (read by the loader at startup)\n";
        }
        if (!report.asiPlugins.empty()) {
            std::string joined;
            for (const std::filesystem::path& plugin : report.asiPlugins) {
                if (!joined.empty())
                    joined += ", ";
                joined += plugin.filename().string();
            }
            out << "  plugins: " << joined << " (loaded as native .asi plugins)\n";
        }
        if (report.vfsOverrideCount > 0) {
            out << "  vfs:     " << report.vfsOverrideCount
                << " override file(s) (served by the VFS at runtime)\n";
        }

        if (report.contentOnly) {
            out << "  entry:   none -- this mod ships content, not Lua\n";
        } else {
            out << "  entry:   " << report.entryScript.string()
                << (report.entryScriptExists ? "" : " (missing)") << "\n";
        }

        if (report.findings.empty()) {
            out << "  OK\n";
            return;
        }

        for (const ValidateFinding& finding : report.findings) {
            out << "  " << (finding.severity == Severity::Error ? "error" : "warning") << ": "
                << finding.message;
            if (finding.line != 0)
                out << " (" << finding.line << ":" << finding.column << ")";
            out << "\n";
        }
    }

    // Parses command line arguments and runs the mod validation command.
    int runValidate(std::span<const std::string> args, std::ostream& out, std::ostream& err)
    {
        std::filesystem::path target;
        bool json = false;

        for (const std::string& arg : args) {
            if (arg == "--json") {
                json = true;
            } else if (target.empty()) {
                target = arg;
            } else {
                err << "validate: unexpected argument '" << arg << "'\n";
                return 1;
            }
        }

        if (target.empty()) {
            err << "validate: usage: crabe-cli validate <path> [--json]\n";
            return 1;
        }

        const ValidateReport report = validateMod(target);
        if (json)
            out << toJson(report).dump(2) << "\n";
        else
            printHuman(report, out);

        return report.exitCode();
    }

} // namespace crabe::cli
