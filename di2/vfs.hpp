#pragma once
#include "mod_catalog.hpp"
#include <atomic>
#include <map>
#include <optional>
#include <string>
#include <vector>
struct Di2VfsProvider {std::string mod;std::filesystem::path file;bool allowLooseMaterials{false};};
class Di2VfsIndex {
 std::filesystem::path game_;
 std::map<std::string,std::vector<Di2VfsProvider>> files_;
public:
 void build(const std::filesystem::path& game,const std::vector<Di2Mod>& mods,Di2ModLog log);
 std::optional<std::string> key(const std::filesystem::path& request) const;
 const Di2VfsProvider* resolve(const std::filesystem::path& request) const;
 const Di2VfsProvider* resolveAsset(const std::filesystem::path& request) const;
 const auto& entries() const {return files_;}
};
bool installDi2Vfs(const std::filesystem::path& game,const std::vector<Di2Mod>& mods,Di2ModLog log);
void drawDi2Vfs();
using Di2FileObserver=void(*)(const std::filesystem::path&);
void setDi2FileObserver(Di2FileObserver observer);
std::optional<std::vector<unsigned char>> readDi2AssetOverride(const char* path,bool material);
