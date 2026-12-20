#pragma once
#include <filesystem>
#include "script_patches.hpp"
#include <string>
#include <vector>
struct Di2CharacterFile {std::string chunk,source;};
struct Di2AudioAlias {std::string name,profile,owner;};
struct Di2Mod {std::string id,name,chunk,source;std::vector<std::string> dependencies,after;std::vector<Di2CharacterFile> characters;std::vector<Di2ScriptPatch> patches;std::vector<Di2AudioAlias> audioAliases;std::filesystem::path root;bool allowLooseMaterials{false};};
using Di2ModLog=void(*)(const char*,...);
std::vector<Di2Mod> discoverDi2Mods(const std::filesystem::path& folder,Di2ModLog log);
