#include "script_patches.hpp"
#include <algorithm>
#include <cstring>
#include <string_view>
namespace {
constexpr int registry=-10000;
std::string normalize(std::string s){for(char& c:s){if(c=='\\')c='/';else if(c>='A'&&c<='Z')c+=32;}while(!s.empty()&&(s[0]=='@'||s[0]=='/'))s.erase(s.begin());return s;}
bool matches(const Di2ScriptPatch& patch,const char* bytes,size_t size,const char* name){
    // Either an exact relative filename suffix, or all configured bytecode
    // constants. Do not match our own plain-text injected scripts.
    if(name){auto path=normalize(name);for(const auto& target:patch.targets){auto wanted=normalize(target);if(path==wanted || (path.size()>wanted.size() && path.ends_with("/"+wanted)))return true;}}
    if(!bytes || size<12 || memcmp(bytes,"\x1bLua\x51\0",6) || patch.constants.empty())return false;
    std::string_view buffer(bytes,size);
    for(const auto& constant:patch.constants){std::string needle=constant;needle+='\0';if(buffer.find(needle)==std::string_view::npos)return false;}
    return true;
}
}
void Di2PatchTracker::release(void* L,const std::string& key){api_.pushstring(L,key.data(),key.size());api_.pushnil(L);api_.rawset(L,registry);}
void Di2PatchTracker::loaded(void* L,const char* bytes,size_t size,const char* name,const std::vector<Di2ScriptPatch>& patches){
    const int top=api_.gettop(L);if(top<1)return;
    std::vector<Di2ScriptPatch> matched;for(const auto& patch:patches)if(matches(patch,bytes,size,name))matched.push_back(patch);
    if(matched.empty())return;
    for(auto& armed:armed_)if(armed.state==L){
        api_.getfield(L,registry,armed.key.c_str());bool same=api_.rawequal(L,top,-1)!=0;api_.settop(L,top);
        if(same){for(const auto& patch:matched)if(std::none_of(armed.patches.begin(),armed.patches.end(),[&](const auto& existing){return existing.owner==patch.owner && existing.chunk==patch.chunk;}))armed.patches.push_back(patch);return;}
    }
    // Bound retention. Never touch a different (possibly destroyed) Lua state.
    unsigned count=0;for(const auto& armed:armed_)if(armed.state==L)++count;
    if(count>=128){auto it=std::find_if(armed_.begin(),armed_.end(),[&](const auto& a){return a.state==L;});release(L,it->key);armed_.erase(it);}
    if(armed_.size()>=512)armed_.erase(armed_.begin());
    std::string key="Crabe.DI2.Patch."+std::to_string(++sequence_);
    api_.pushstring(L,key.data(),key.size());api_.pushvalue(L,top);api_.rawset(L,registry);
    armed_.push_back({L,std::move(key),std::move(matched)});
}
std::vector<Di2ScriptPatch> Di2PatchTracker::take(void* L,int nargs){
    const int top=api_.gettop(L),function=top-nargs;std::vector<Di2ScriptPatch> result;
    if(nargs<0 || function<1)return result;
    for(auto it=armed_.begin();it!=armed_.end();){
        if(it->state!=L){++it;continue;}
        api_.getfield(L,registry,it->key.c_str());bool same=api_.rawequal(L,function,-1)!=0;api_.settop(L,top);
        if(same){for(auto patch:it->patches){patch.functionReference=it->key;result.push_back(std::move(patch));}it=armed_.erase(it);}
        else ++it;
    }
    return result;
}
bool Di2PatchTracker::useEnvironment(void* L,int functionIndex,const Di2ScriptPatch& patch){
    if(!api_.getfenv || !api_.setfenv || patch.functionReference.empty())return false;
    const int top=api_.gettop(L),index=functionIndex>0?functionIndex:top+functionIndex+1;
    if(index<1 || index>top)return false;
    api_.getfield(L,registry,patch.functionReference.c_str());
    api_.getfenv(L,-1);
    const bool ok=api_.setfenv(L,index)!=0;
    api_.settop(L,top);
    return ok;
}
void Di2PatchTracker::complete(void* L,const std::vector<Di2ScriptPatch>& patches){
    for(const auto& patch:patches)if(!patch.functionReference.empty())release(L,patch.functionReference);
}
