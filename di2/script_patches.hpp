#pragma once
#include <string>
#include <vector>
#include <cstddef>
struct Di2ScriptPatch {
    std::string owner,chunk,source;
    std::vector<std::string> constants,targets;
    std::string functionReference; // Runtime only; original closure retained through execution.
};
struct Di2PatchApi {
    int(__cdecl* gettop)(void*);void(__cdecl* settop)(void*,int);
    void(__cdecl* getfield)(void*,int,const char*);
    void(__cdecl* pushstring)(void*,const char*,size_t);
    void(__cdecl* pushvalue)(void*,int);void(__cdecl* pushnil)(void*);
    void(__cdecl* rawset)(void*,int);int(__cdecl* rawequal)(void*,int,int);
    void(__cdecl* getfenv)(void*,int);int(__cdecl* setfenv)(void*,int);
};
// One instance per script thread. Functions are retained in the Lua registry,
// so interleaved loads cannot attach a patch to an unrelated pcall.
class Di2PatchTracker {
public:
    explicit Di2PatchTracker(Di2PatchApi api):api_(api){}
    void loaded(void* L,const char* bytes,size_t size,const char* name,const std::vector<Di2ScriptPatch>& patches);
    std::vector<Di2ScriptPatch> take(void* L,int nargs);
    bool useEnvironment(void* L,int functionIndex,const Di2ScriptPatch& patch);
    void complete(void* L,const std::vector<Di2ScriptPatch>& patches);
private:
    struct Armed {void* state;std::string key;std::vector<Di2ScriptPatch> patches;};
    void release(void* L,const std::string& key);
    Di2PatchApi api_;std::vector<Armed> armed_;unsigned long long sequence_=0;
};
