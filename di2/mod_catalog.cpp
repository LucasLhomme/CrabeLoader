#include "mod_catalog.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <map>
#include <set>
#include <algorithm>
#include <cctype>
namespace {
bool within(const std::filesystem::path& p,const std::filesystem::path& root){auto rel=p.lexically_relative(root);return !rel.empty() && !rel.is_absolute() && *rel.begin()!="..";}
std::string read(const std::filesystem::path& p,size_t limit){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("file unreadable");std::string text;char buffer[4096];while(f){f.read(buffer,sizeof(buffer));text.append(buffer,size_t(f.gcount()));if(text.size()>limit)throw std::runtime_error("file exceeds prototype size limit");}return text;}
}
std::vector<Di2Mod> discoverDi2Mods(const std::filesystem::path& directory,Di2ModLog log){
 std::map<std::string,Di2Mod> found;std::set<std::string> duplicates;
 if(!std::filesystem::is_directory(directory))return {};
 const auto root=std::filesystem::weakly_canonical(directory);
 std::vector<std::filesystem::path> folders;
 for(const auto& e:std::filesystem::directory_iterator(root))if(e.is_directory())folders.push_back(e.path());
 std::sort(folders.begin(),folders.end());
 for(const auto& folder:folders){
  if(!std::filesystem::is_regular_file(folder/"mod.json"))continue;
  try{
   auto canonical=std::filesystem::weakly_canonical(folder);
   if(!within(canonical,root))throw std::runtime_error("mod folder resolves outside mods");
   auto j=nlohmann::json::parse(read(canonical/"mod.json",32768));
   if(!j.value("enabled",true))continue;
   auto games=j.value("games",std::vector<std::string>{});
   if(std::find(games.begin(),games.end(),"di2")==games.end()){log("MOD SKIP %s: manifest does not declare games=[di2]",folder.filename().string().c_str());continue;}
   Di2Mod m;m.root=canonical;m.id=j.at("id").get<std::string>();m.name=j.at("name").get<std::string>();
   if(m.id.empty() || m.name.empty())throw std::runtime_error("empty mod identity");
   auto entry=std::filesystem::path(j.at("entry").get<std::string>());
   if(entry.empty() || entry.is_absolute())throw std::runtime_error("entry must be relative");
   auto file=std::filesystem::weakly_canonical(canonical/entry);
   if(!within(file,canonical))throw std::runtime_error("entry resolves outside mod folder");
   m.source=read(file,65536);m.chunk="@"+file.generic_string();
   const auto characterFolder=canonical/"characters";
   if(std::filesystem::exists(characterFolder)){
    auto characterRoot=std::filesystem::weakly_canonical(characterFolder);
    if(!within(characterRoot,canonical))throw std::runtime_error("characters folder resolves outside mod");
    std::vector<std::filesystem::path> declarations;
    for(const auto& e:std::filesystem::directory_iterator(characterRoot)){
     if(e.path().extension()!=".lua")continue;
     auto declaration=std::filesystem::weakly_canonical(e.path());
     if(!within(declaration,characterRoot))throw std::runtime_error("character file resolves outside characters folder");
     if(!std::filesystem::is_regular_file(declaration))throw std::runtime_error("character declaration is not a regular file");
     declarations.push_back(declaration);
    }
    if(declarations.size()>128)throw std::runtime_error("more than 128 character files");
    std::sort(declarations.begin(),declarations.end());
    for(const auto& declaration:declarations)m.characters.push_back({"@"+declaration.generic_string(),read(declaration,65536)});
   }
   if(j.contains("luaPatches")){
    if(!j["luaPatches"].is_array() || j["luaPatches"].size()>16)throw std::runtime_error("luaPatches must contain at most 16 declarations");
    for(const auto& declaration:j["luaPatches"]){
     const auto relative=std::filesystem::path(declaration.at("file").get<std::string>());
     if(relative.empty() || relative.is_absolute())throw std::runtime_error("patch file must be relative");
     const auto file=std::filesystem::weakly_canonical(canonical/relative);
     if(!within(file,canonical))throw std::runtime_error("patch resolves outside mod folder");
     Di2ScriptPatch patch;patch.owner=m.id;patch.chunk="@"+file.generic_string();patch.source=read(file,65536);
     patch.constants=declaration.value("matchConstants",std::vector<std::string>{});
     patch.targets=declaration.value("targets",std::vector<std::string>{});
     if(patch.constants.empty() && patch.targets.empty())throw std::runtime_error("patch needs constants or targets");
     if(patch.constants.size()>16 || patch.targets.size()>16)throw std::runtime_error("too many patch selectors");
     for(const auto& value:patch.constants)if(value.size()<4 || value.size()>128 || value.find('\0')!=std::string::npos)throw std::runtime_error("patch constants must be 4..128 bytes without NUL");
     for(const auto& value:patch.targets)if(value.empty() || value.size()>256 || value.find('\0')!=std::string::npos)throw std::runtime_error("invalid patch target");
     m.patches.push_back(std::move(patch));
    }
   }
   if(j.contains("audioAliases")){
    if(!j["audioAliases"].is_array()||j["audioAliases"].size()>32)throw std::runtime_error("audioAliases must contain at most 32 entries");
    auto valid=[](const std::string& s){return !s.empty()&&s.size()<=31&&std::all_of(s.begin(),s.end(),[](unsigned char c){return std::isalnum(c)||c=='_'||c=='-'||c=='.';});};
    std::set<std::string> aliases;
    for(const auto& row:j["audioAliases"]){Di2AudioAlias a{row.at("name").get<std::string>(),row.at("profile").get<std::string>(),m.id};
     if(!valid(a.name)||!valid(a.profile))throw std::runtime_error("audio alias/profile must be simple basenames, at most 31 bytes");
     std::transform(a.name.begin(),a.name.end(),a.name.begin(),[](unsigned char c){return char(std::tolower(c));});
     std::transform(a.profile.begin(),a.profile.end(),a.profile.begin(),[](unsigned char c){return char(std::tolower(c));});
     auto ext=std::filesystem::path(a.name).extension().string();
     if((ext!=".fev"&&ext!=".fsb")||std::filesystem::path(a.profile).extension()!=ext||a.name==a.profile||!aliases.insert(a.name).second)throw std::runtime_error("audio alias needs a distinct same-format profile and unique name");
     m.audioAliases.push_back(std::move(a));
    }
   }
   m.allowLooseMaterials=j.value("allowLooseMaterials",false);
   m.dependencies=j.value("dependencies",std::vector<std::string>{});m.after=j.value("loadAfter",std::vector<std::string>{});
   if(found.contains(m.id)){duplicates.insert(m.id);log("MOD duplicate id disabled: %s",m.id.c_str());}
   else if(found.size()<64)found.emplace(m.id,std::move(m));
   else log("MOD SKIP %s: prototype 64-mod limit",m.id.c_str());
  }catch(const std::exception& e){log("MOD REJECT %s: %s",folder.filename().string().c_str(),e.what());}
 }
 for(const auto& id:duplicates)found.erase(id);
 bool removed=true;
 while(removed){removed=false;for(auto it=found.begin();it!=found.end();){bool missing=std::any_of(it->second.dependencies.begin(),it->second.dependencies.end(),[&](const auto& id){return !found.contains(id);});if(missing){log("MOD SKIP %s: missing dependency",it->first.c_str());it=found.erase(it);removed=true;}else ++it;}}
 std::vector<Di2Mod> ordered;std::set<std::string> ready;
 while(!found.empty()){
  auto eligible=std::find_if(found.begin(),found.end(),[&](const auto& item){auto wait=[&](const auto& id){return found.contains(id) && !ready.contains(id);};return !std::any_of(item.second.dependencies.begin(),item.second.dependencies.end(),wait) && !std::any_of(item.second.after.begin(),item.second.after.end(),wait);});
  if(eligible==found.end()){for(const auto& [id,m]:found)log("MOD SKIP %s: unresolved dependency/loadAfter cycle",id.c_str());break;}
  ready.insert(eligible->first);ordered.push_back(std::move(eligible->second));found.erase(eligible);
 }
 return ordered;
}
