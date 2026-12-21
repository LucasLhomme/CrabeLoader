/*
** CrabeLoader
** File description:
** Implements planModEntry: resolves a mod folder's entry script, or the loose .lua fallback.
** Every path decision a mod folder gets is made here, so the loader and crabe-cli cannot disagree.
** Runs nothing and compiles nothing; it only answers what would run.
**
** Authors: @LucasLhomme
*/

#include "domain/mods/mod_entry.hpp"

#include "domain/mods/mod_manifest.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>
#include <system_error>
#include <utility>

namespace crabe::domain {

namespace {

    // Joins string tokens with commas and single quotes for readable diagnostics.
    [[nodiscard]] std::string quoteAndJoin(const std::vector<std::string>& names)
    {
        std::string out;
        for (const std::string& name : names) {
            if (!out.empty())
                out += ", ";
            out += '\'';
            out += name;
            out += '\'';
        }
        return out;
    }

    // Lowercases ASCII letters for case-insensitive file extension comparisons.
    [[nodiscard]] std::string lowercase(std::string_view text)
    {
        std::string out(text);
        std::ranges::transform(out, out.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return out;
    }

    // Converts a path to UTF-8 text without throwing on unusual filenames.
    [[nodiscard]] std::string utf8(const std::filesystem::path& path)
    {
        const std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    }

    // Returns true if the path extension matches expected (lowercase, with leading dot).
    [[nodiscard]] bool hasExtensionIgnoreCase(const std::filesystem::path& path,
                                              std::string_view expected)
    {
        return lowercase(utf8(path.extension())) == expected;
    }

    // Returns true if the mod contains any non-Lua payload recognized at runtime.
    [[nodiscard]] bool hasNonLuaContent(const ModEntryPlan& plan) noexcept
    {
        return !plan.contentDirectories.empty() || !plan.asiPlugins.empty() ||
               plan.vfsOverrideCount > 0;
    }

} // namespace

// Returns true if the plan specifies neither an entry script nor loose scripts.
bool ModEntryPlan::runsNothing() const noexcept
{
    return !entryScriptExists && looseScripts.empty();
}

// Returns true if the mod has non-Lua content but no executable Lua scripts.
bool ModEntryPlan::isContentOnly() const noexcept
{
    return runsNothing() && hasNonLuaContent(*this);
}

// Returns true if the mod contains no Lua scripts, content directories, .asi plugins, or VFS overrides.
bool ModEntryPlan::isEmpty() const noexcept
{
    return runsNothing() && !hasNonLuaContent(*this);
}

// Formats the candidate entry script names tried during resolution.
std::string ModEntryPlan::describeTriedEntryNames() const
{
    return quoteAndJoin(triedEntryNames);
}

// Formats the detected content directories as a comma-separated list.
std::string ModEntryPlan::describeContentDirectories() const
{
    return quoteAndJoin(contentDirectories);
}

// Formats all detected non-Lua payloads (content directories, .asi plugins, VFS overrides).
std::string ModEntryPlan::describeNonLuaContent() const
{
    std::string out;
    auto appendPart = [&](const std::string& part) {
        if (!out.empty())
            out += ", ";
        out += part;
    };

    if (!contentDirectories.empty())
        appendPart(describeContentDirectories());
    if (!asiPlugins.empty())
        appendPart(std::format("{} .asi plugin(s)", asiPlugins.size()));
    if (vfsOverrideCount > 0)
        appendPart(std::format("{} VFS override file(s)", vfsOverrideCount));
    return out;
}

// Resolves entry scripts, content directories, .asi plugins, and VFS overrides for a mod folder.
ModEntryPlan planModEntry(const std::filesystem::path& modPath, const std::string& modName,
                          const ModManifest& manifest)
{
    ModEntryPlan plan;
    std::error_code ec;

    if (manifest.isValid() && !manifest.getEntry().empty()) {
        plan.entryScript = modPath / manifest.getEntry();
        plan.triedEntryNames.push_back(manifest.getEntry() + " (declared as \"entry\" in mod.json)");
    } else {
        const std::filesystem::path mainScript = modPath / "main.lua";
        plan.triedEntryNames.emplace_back("main.lua");
        if (std::filesystem::exists(mainScript, ec)) {
            plan.entryScript = mainScript;
        } else {
            plan.entryScript = modPath / (modName + ".lua");
            plan.triedEntryNames.push_back(modName + ".lua");
        }
    }

    for (const std::array<std::string_view, 3>* names :
         { &kCharacterDirectories, &kSkillTreeDirectories }) {
        for (const std::string_view name : *names) {
            if (std::filesystem::is_directory(modPath / name, ec)) {
                plan.contentDirectories.emplace_back(name);
                break;
            }
        }
    }

    std::error_code iterEc;
    for (std::filesystem::directory_iterator it(modPath, iterEc), end; !iterEc && it != end;
         it.increment(iterEc)) {
        std::error_code typeEc;
        if (it->is_regular_file(typeEc) && hasExtensionIgnoreCase(it->path(), ".asi"))
            plan.asiPlugins.push_back(it->path());
    }
    std::ranges::sort(plan.asiPlugins, {}, [](const std::filesystem::path& file) {
        return lowercase(utf8(file.filename()));
    });

    std::error_code vfsEc;
    for (std::filesystem::recursive_directory_iterator it(modPath, vfsEc), end; !vfsEc && it != end;
         it.increment(vfsEc)) {
        std::error_code typeEc;
        if (!it->is_regular_file(typeEc))
            continue;

        const std::filesystem::path relPath = std::filesystem::relative(it->path(), modPath, typeEc);
        if (typeEc)
            continue;

        const std::string relStr = relPath.generic_string();
        if (relStr == "mod.json" || relStr == "manifest.json")
            continue;
        if (hasExtensionIgnoreCase(relPath, ".asi") || hasExtensionIgnoreCase(relPath, ".lua"))
            continue;

        ++plan.vfsOverrideCount;
    }

    plan.entryScriptExists = std::filesystem::exists(plan.entryScript, ec);
    if (plan.entryScriptExists)
        return plan;

    std::error_code luaEc;
    for (std::filesystem::directory_iterator it(modPath, luaEc), end; !luaEc && it != end;
         it.increment(luaEc)) {
        std::error_code typeEc;
        if (it->is_regular_file(typeEc) && hasExtensionIgnoreCase(it->path(), ".lua"))
            plan.looseScripts.push_back(it->path());
    }

    return plan;
}

} // namespace crabe::domain
