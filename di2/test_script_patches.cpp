#include "script_patches.hpp"
extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}
#include <cstdio>
#include <cstring>
template<class T,class U>static T cast(U pointer){return reinterpret_cast<T>(pointer);}
int main(){
    Di2PatchApi api{cast<decltype(api.gettop)>(lua_gettop),cast<decltype(api.settop)>(lua_settop),cast<decltype(api.getfield)>(lua_getfield),cast<decltype(api.pushstring)>(lua_pushlstring),cast<decltype(api.pushvalue)>(lua_pushvalue),cast<decltype(api.pushnil)>(lua_pushnil),cast<decltype(api.rawset)>(lua_rawset),cast<decltype(api.rawequal)>(lua_rawequal),cast<decltype(api.getfenv)>(lua_getfenv),cast<decltype(api.setfenv)>(lua_setfenv)};
    Di2PatchTracker tracker(api);auto L=luaL_newstate();auto other=luaL_newstate();luaL_openlibs(L);luaL_openlibs(other);
    std::vector<Di2ScriptPatch> patches={{"test","patch.lua","patched=true;return Data.DBName=='ActorList'",{"ActorList","avg_captainmarvel_teamup"},{"gamedb/core/avengers_actors.lua"}}};
    std::string bytes("\x1bLua\x51\0",6);bytes.append(6,'\0');bytes.append("ActorList",10);bytes.append("avg_captainmarvel_teamup",sizeof("avg_captainmarvel_teamup"));
    if(luaL_loadstring(L,"Data={DBName='ActorList'};return 3,6"))return 1;
    lua_newtable(L);if(!lua_setfenv(L,1))return 16;
    tracker.loaded(L,bytes.data(),bytes.size(),nullptr,patches);
    tracker.loaded(L,bytes.data(),bytes.size(),nullptr,patches); // Same closure seen by both load hooks.
    if(lua_gettop(L)!=1)return 2;
    if(luaL_loadstring(L,"return 99"))return 3;
    if(!tracker.take(L,0).empty() || lua_pcall(L,0,1,0) || lua_tonumber(L,-1)!=99)return 4;
    lua_settop(L,1);lua_pushinteger(L,7);
    auto matched=tracker.take(L,1);
    if(matched.size()!=1 || lua_gettop(L)!=2)return 5;
    if(lua_pcall(L,1,2,0) || lua_tonumber(L,1)!=3 || lua_tonumber(L,2)!=6)return 6;
    const int saved=lua_gettop(L);
    if(luaL_loadbuffer(L,matched[0].source.data(),matched[0].source.size(),matched[0].chunk.c_str()) || !tracker.useEnvironment(L,-1,matched[0]) || lua_pcall(L,0,1,0) || !lua_toboolean(L,-1))return 7;
    tracker.complete(L,matched);lua_getglobal(L,"Data");if(!lua_isnil(L,-1))return 17;lua_pop(L,1);
    lua_settop(L,saved);if(lua_tonumber(L,1)!=3 || lua_tonumber(L,2)!=6)return 8;
    // Two distinct closures compiled from identical text must remain independent.
    lua_settop(L,0);luaL_loadstring(L,"return 1");tracker.loaded(L,bytes.data(),bytes.size(),nullptr,patches);
    luaL_loadstring(L,"return 1");if(!tracker.take(L,0).empty())return 9;lua_pop(L,1);
    auto repeated=tracker.take(L,0);if(repeated.size()!=1 || !tracker.take(L,0).empty())return 10;tracker.complete(L,repeated);
    lua_settop(L,0);luaL_loadstring(L,"error('original failure')");
    tracker.loaded(L,nullptr,0,"@F:\\assets\\GameDB\\Core\\Avengers_Actors.lua",patches);
    auto failed=tracker.take(L,0);if(failed.size()!=1 || lua_pcall(L,0,0,0)==0)return 11;tracker.complete(L,failed);
    if(!strstr(lua_tostring(L,-1),"original failure"))return 12;
    lua_settop(L,0);luaL_loadstring(L,"return 1");tracker.loaded(L,"ActorList avg_captainmarvel_teamup",32,nullptr,patches);
    if(!tracker.take(L,0).empty())return 13; // Plain source is not a bytecode constant match.
    tracker.loaded(L,bytes.data(),bytes.size(),nullptr,patches);
    luaL_loadstring(other,"return 1");auto last=tracker.take(L,0);if(!tracker.take(other,0).empty() || last.size()!=1)return 14;tracker.complete(L,last);
    // Consumed closure references are released from the registry.
    lua_settop(L,0);lua_pushnil(L);
    while(lua_next(L,LUA_REGISTRYINDEX)){
        if(lua_type(L,-2)==LUA_TSTRING && strstr(lua_tostring(L,-2),"Crabe.DI2.Patch.")==lua_tostring(L,-2))return 15;
        lua_pop(L,1);
    }
    lua_close(other);lua_close(L);
    puts("Script patches PASS: exact closures, interleaved calls, duplicate load observation, arguments/results, original errors, path/bytecode matching, state isolation, private script environments and registry release");return 0;
}
