#pragma once
#include <string>
#include <cstddef>
#include <cstring>
namespace crabe::infrastructure {
class LuaCall {
public:
 using t_lua_cfunction=int(__cdecl*)(void*);
 struct Api {
 int(__cdecl* gettop)(void*);void(__cdecl* settop)(void*,int);
 const char*(__cdecl* tostring)(void*,int,size_t*);
 int(__cdecl* isnumber)(void*,int);double(__cdecl* tonumber)(void*,int);int(__cdecl* toboolean)(void*,int);
 void(__cdecl* pushnumber)(void*,double);void(__cdecl* pushboolean)(void*,int);
 void(__cdecl* pushstring)(void*,const char*,size_t);void(__cdecl* pushclosure)(void*,t_lua_cfunction,int);
 void(__cdecl* getfield)(void*,int,const char*);void(__cdecl* rawset)(void*,int);
 int(__cdecl* loadbuffer)(void*,const char*,size_t,const char*);int(__cdecl* pcall)(void*,int,int,int);
 void(*log)(const char*,...);
 } api{};
 static LuaCall& get(){static LuaCall instance;return instance;}
 int getTop(void* L){return api.gettop(L);}
 const char* argToString(void* L,int index){return api.tostring(L,index,nullptr);}
 bool isNumber(void* L,int index){return api.isnumber(L,index)!=0;}
 double argToNumber(void* L,int index,double fallback=0){return isNumber(L,index)?api.tonumber(L,index):fallback;}
 bool argToBoolean(void* L,int index,bool fallback=false){return getTop(L)>=index?api.toboolean(L,index)!=0:fallback;}
 void pushNumber(void* L,double n){api.pushnumber(L,n);}
 void pushBoolean(void* L,bool b){api.pushboolean(L,b);}
 void pushString(void* L,const std::string& value){api.pushstring(L,value.data(),value.size());}
 bool runSnippet(void* L,const std::string& code){
  int top=getTop(L);int status=api.loadbuffer(L,code.data(),code.size(),"@di2_ui_bridge");
  if(!status)status=api.pcall(L,0,0,0);
  if(status)api.log("Lua UI bridge error: %s",argToString(L,-1));api.settop(L,top);return status==0;
 }
 bool registerNativeFunction(void* L,const char* table,const char* name,t_lua_cfunction fn){
  int top=getTop(L);api.getfield(L,-10002,table);
  api.pushstring(L,name,strlen(name));api.pushclosure(L,fn,0);api.rawset(L,-3);api.settop(L,top);return true;
 }
 void reportBindingError(const char* name){api.log("ImGui binding failed: %s",name);}
};
}
