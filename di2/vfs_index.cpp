#include "vfs.hpp"
#include <algorithm>
#include <stdexcept>
#include <windows.h>
namespace {
bool within(const std::filesystem::path& p,const std::filesystem::path& root){
 auto r=p.lexically_relative(root);return !r.empty() && !r.is_absolute() && *r.begin()!="..";
}
std::string lower(std::string s){for(char& c:s){if(c=='\\')c='/';if(c>='A'&&c<='Z')c+=32;}return s;}
}
std::optional<std::string> Di2VfsIndex::key(const std::filesystem::path& request) const {
 auto s=lower(request.generic_string());
 if(s.empty() || s.find('\0')!=s.npos || s.find(':',2)!=s.npos || s.starts_with("//") || s.starts_with("\\\\"))return {};
 const auto root=lower(game_.generic_string());
 if(s.starts_with(root+"/"))s.erase(0,root.size()+1);
 else if(request.is_absolute() || request.has_root_name() || request.has_root_directory())return {};
 while(s.starts_with("./"))s.erase(0,2);
 // Only game asset requests are eligible. No save/config/log redirection.
 if(!s.starts_with("assets/"))return {};
 s.erase(0,7);
 if(s.empty())return {};
 size_t start=0;
 while(start<=s.size()){
  auto end=s.find('/',start);if(end==s.npos)end=s.size();auto component=s.substr(start,end-start);
  if(component.empty() || component=="." || component==".." || component.find(':')!=component.npos || component.back()=='.' || component.back()==' ')return {};
  if(end==s.size())break;start=end+1;
 }
 return s;
}
void Di2VfsIndex::build(const std::filesystem::path& game,const std::vector<Di2Mod>& mods,Di2ModLog log){
 game_=std::filesystem::absolute(game).lexically_normal();files_.clear();
 for(const auto& mod:mods){
  try{
   const auto modRoot=std::filesystem::weakly_canonical(mod.root);
   const auto assets=modRoot/"assets";
   if(!std::filesystem::exists(assets))continue;
   if(GetFileAttributesW(assets.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)throw std::runtime_error("asset mount is a reparse point");
   if(!within(std::filesystem::weakly_canonical(assets),modRoot))throw std::runtime_error("assets folder escapes mod");
   size_t count=0;
   for(auto it=std::filesystem::recursive_directory_iterator(assets);it!=std::filesystem::recursive_directory_iterator();++it){
    if(GetFileAttributesW(it->path().c_str())&FILE_ATTRIBUTE_REPARSE_POINT)throw std::runtime_error("asset reparse points are not supported");
    const auto canonical=std::filesystem::weakly_canonical(it->path());
    if(!within(canonical,modRoot)){if(it->is_directory())it.disable_recursion_pending();throw std::runtime_error("asset resolves outside mod");}
    if(!it->is_regular_file())continue;
    auto k=key(std::filesystem::path("assets")/it->path().lexically_relative(assets));
    if(!k)throw std::runtime_error("invalid virtual asset path");
    if(++count>100000)throw std::runtime_error("asset count limit exceeded");
   }
   // Validate a complete mount before publishing any of its providers.
   std::vector<std::pair<std::string,Di2VfsProvider>> pending;
   for(const auto& entry:std::filesystem::recursive_directory_iterator(assets))if(entry.is_regular_file()){
    auto k=key(std::filesystem::path("assets")/entry.path().lexically_relative(assets));
    pending.push_back({*k,{mod.id,std::filesystem::weakly_canonical(entry.path()),mod.allowLooseMaterials}});
   }
   std::sort(pending.begin(),pending.end(),[](const auto& a,const auto& b){return a.first<b.first;});
   for(size_t i=1;i<pending.size();++i)if(pending[i-1].first==pending[i].first)throw std::runtime_error("case-insensitive duplicate asset");
   for(auto& item:pending)files_[item.first].push_back(std::move(item.second));
   log("VFS mount %s: %u assets",mod.id.c_str(),unsigned(pending.size()));
  }catch(const std::exception& e){log("VFS mount rejected %s: %s",mod.id.c_str(),e.what());}
 }
 size_t conflicts=0;
 for(const auto& [path,providers]:files_)if(providers.size()>1){++conflicts;log("VFS conflict assets/%s: winner=%s providers=%u (later resolved mod wins)",path.c_str(),providers.back().mod.c_str(),unsigned(providers.size()));}
 log("VFS indexed %u paths; %u conflicts",unsigned(files_.size()),unsigned(conflicts));
}
const Di2VfsProvider* Di2VfsIndex::resolve(const std::filesystem::path& request) const {
 auto k=key(request);if(!k)return nullptr;auto it=files_.find(*k);return it==files_.end()?nullptr:&it->second.back();
}
const Di2VfsProvider* Di2VfsIndex::resolveAsset(const std::filesystem::path& request) const {
 if(request.is_absolute() || request.has_root_name() || request.has_root_directory())return resolve(request);
 auto direct=resolve(request);if(direct)return direct;
 return resolve(std::filesystem::path("assets")/request);
}
