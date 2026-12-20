#include "actor_states.hpp"
#include "actor_state_profile.hpp"
#include "di2_lua_bridge.hpp"
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <initializer_list>
namespace {
using U=std::uintptr_t;
using GetMask=const void*(__thiscall*)(void*,const char*,const char*);
using GetData=void*(__cdecl*)(std::uint32_t,std::uint32_t);
using Apply=bool(__thiscall*)(void*,const void*);
using Filter=bool(__cdecl*)(U,const void*);
struct Config {U manager=0,category=0,type=0;GetMask mask=nullptr;GetData data=nullptr;Apply add=nullptr,remove=nullptr;Filter test=nullptr;} cfg;
ActorStateLog logger=nullptr;
const char* names[]={"IgnoredByEnemies","StealthInvisible","Invulnerable","ImmuneToMelee","ExplosionForceImmune"};
struct Owned {std::uint32_t actor=0;int name=-1;};Owned owned[64];
int nameIndex(const char* name){if(!name)return -1;for(int i=0;i<5;++i)if(!strcmp(names[i],name))return i;return -1;}
U callTarget(U instruction){if(*reinterpret_cast<unsigned char*>(instruction)!=0xe8)return 0;return instruction+5+*reinterpret_cast<std::int32_t*>(instruction+1);}
bool matches(U base,const di2stateprofile::Site& site){for(unsigned i=0;i<site.length;++i)if(site.mask[i] && *(reinterpret_cast<unsigned char*>(base+site.rva)+i)!=site.bytes[i])return false;return true;}
bool resolveUnsafe(){
 if(cfg.mask)return true;
 U base=reinterpret_cast<U>(GetModuleHandleW(nullptr));
 auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
 if(nt->FileHeader.TimeDateStamp!=0x58544921 || nt->OptionalHeader.SizeOfImage!=0x184d000)return false;
 using namespace di2stateprofile;
 const Site* sites[]={&addHandler,&removeHandler,&testHandler,&getMask,&getData,&addState,&removeState,&filterAny};
 for(auto site:sites)if(!matches(base,*site))return false;
 U a=base+addHandler.rva,r=base+removeHandler.rva,t=base+testHandler.rva;
 for(U handler:{a,r}){
  if(*reinterpret_cast<std::uint32_t*>(handler+0x0f)!=base+0x1645fd0 || *reinterpret_cast<std::uint32_t*>(handler+0x15)!=base+0x11dd700 || *reinterpret_cast<std::uint32_t*>(handler+0x2e)!=base+0x16b7304)return false;
  if(callTarget(handler+0x19)!=base+getMask.rva || callTarget(handler+0x37)!=base+getData.rva)return false;
 }
 if(callTarget(a+0x46)!=base+addState.rva || callTarget(r+0x46)!=base+removeState.rva || callTarget(t+0x42)!=base+getData.rva || callTarget(t+0x57)!=base+filterAny.rva)return false;
 if(strcmp(reinterpret_cast<const char*>(base+0x11dd700),"ActorState"))return false;
 cfg={base+0x1645fd0,base+0x11dd700,base+0x16b7304,reinterpret_cast<GetMask>(base+getMask.rva),reinterpret_cast<GetData>(base+getData.rva),reinterpret_cast<Apply>(base+addState.rva),reinterpret_cast<Apply>(base+removeState.rva),reinterpret_cast<Filter>(base+filterAny.rva)};
 return true;
}
bool resolve(){__try{return resolveUnsafe();}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
const void* maskFor(int index){void* manager=*reinterpret_cast<void**>(cfg.manager);return manager?cfg.mask(manager,reinterpret_cast<const char*>(cfg.category),names[index]):nullptr;}
void* dataFor(std::uint32_t actor){return cfg.data(actor,*reinterpret_cast<std::uint16_t*>(cfg.type));}
bool has(void* data,const void* mask){return data && mask && cfg.test(*reinterpret_cast<U*>(reinterpret_cast<U>(data)+8),mask);}
bool supported(int index){__try{return index>=0 && resolve() && maskFor(index)!=nullptr;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
bool test(std::uint32_t actor,int index){__try{if(!actor || index<0 || !resolve())return false;auto mask=maskFor(index);return mask && has(dataFor(actor),mask);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
bool set(std::uint32_t actor,int index,bool on){
 __try{
  if(!actor || index<0 || !resolve())return false;
  const void* mask=maskFor(index);if(!mask)return false;
  void* data=dataFor(actor);
  int entry=-1,free=-1;
  for(int i=0;i<64;++i){if(owned[i].actor==actor && owned[i].name==index)entry=i;if(!owned[i].actor)free=i;}
  if(!data){if(entry>=0)owned[entry]={};return !on;}
  bool before=has(data,mask);
  if(on){
   if(before)return true; // Preserve pre-existing states: do not claim ownership.
   if(entry<0){if(free<0)return false;entry=free;owned[entry]={actor,index};}
   return cfg.add(data,mask) && has(data,mask);
  }
  if(entry<0)return true; // Never clear a state the prototype did not add.
  if(before && (!cfg.remove(data,mask) || has(data,mask)))return false;
  owned[entry]={};return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool clearOwned(){bool ok=true;for(unsigned i=0;i<64;++i)if(owned[i].actor && !set(owned[i].actor,owned[i].name,false))ok=false;return ok;}
using crabe::infrastructure::LuaCall;
std::uint32_t actorArg(void* L){double value=LuaCall::get().argToNumber(L,1);return std::isfinite(value) && value>0 && value<=4294967295.0 && value==std::floor(value)?std::uint32_t(value):0;}
int __cdecl luaSupported(void* L){int index=nameIndex(LuaCall::get().argToString(L,1));LuaCall::get().pushBoolean(L,supported(index));return 1;}
int __cdecl luaTest(void* L){auto& lua=LuaCall::get();lua.pushBoolean(L,test(actorArg(L),nameIndex(lua.argToString(L,2))));return 1;}
int __cdecl luaSet(void* L){auto& lua=LuaCall::get();lua.pushBoolean(L,set(actorArg(L),nameIndex(lua.argToString(L,2)),lua.argToBoolean(L,3)));return 1;}
int __cdecl luaClear(void* L){LuaCall::get().pushBoolean(L,clearOwned());return 1;}
}
void registerActorStates(void* L,ActorStateLog log){
 logger=log;bool cleared=clearOwned();
 auto& lua=crabe::infrastructure::LuaCall::get();
 lua.runSnippet(L,"Crabe.ActorStates=Crabe.ActorStates or {}; _DI2ActorStates=Crabe.ActorStates");
 lua.registerNativeFunction(L,"_DI2ActorStates","supported",luaSupported);
 lua.registerNativeFunction(L,"_DI2ActorStates","test",luaTest);
 lua.registerNativeFunction(L,"_DI2ActorStates","set",luaSet);
 lua.registerNativeFunction(L,"_DI2ActorStates","clearOwned",luaClear);
 logger("DI2 actor-state bridge: measured profile %s, prior owned states cleared=%d",resolve()?"matched":"unavailable",cleared);
}
#ifdef DI2_ACTOR_STATES_TEST
namespace {
struct FakeData {U pad0=0,pad1=0,bits=0;} fake;
std::uint32_t fakeBits=0,masks[5]={1,2,4,8,16};std::uint16_t fakeType=77;void* fakeManager=reinterpret_cast<void*>(1);
const void* __fastcall fakeMask(void*,void*,const char* category,const char* name){if(strcmp(category,"ActorState"))return nullptr;int i=nameIndex(name);return i<0?nullptr:&masks[i];}
void* __cdecl fakeData(std::uint32_t actor,std::uint32_t type){return actor==42 && type==77?&fake:nullptr;}
bool __fastcall fakeAdd(void* data,void*,const void* mask){*reinterpret_cast<std::uint32_t*>(static_cast<FakeData*>(data)->bits)|=*static_cast<const std::uint32_t*>(mask);return true;}
bool __fastcall fakeRemove(void* data,void*,const void* mask){*reinterpret_cast<std::uint32_t*>(static_cast<FakeData*>(data)->bits)&=~*static_cast<const std::uint32_t*>(mask);return true;}
bool __cdecl fakeFilter(U bits,const void* mask){return bits && (*reinterpret_cast<std::uint32_t*>(bits)&*static_cast<const std::uint32_t*>(mask))!=0;}
}
bool testActorStateBridge(){
 fake.bits=reinterpret_cast<U>(&fakeBits);
 cfg={reinterpret_cast<U>(&fakeManager),reinterpret_cast<U>("ActorState"),reinterpret_cast<U>(&fakeType),reinterpret_cast<GetMask>(&fakeMask),fakeData,reinterpret_cast<Apply>(&fakeAdd),reinterpret_cast<Apply>(&fakeRemove),fakeFilter};
 if(!supported(1) || supported(-1) || set(0,1,true) || set(99,1,true))return false;
 if(!set(42,1,true) || !test(42,1) || !set(42,1,false) || test(42,1))return false;
 fakeBits=2;if(!set(42,1,true) || !set(42,1,false) || fakeBits!=2)return false; // Existing flag is preserved.
 fakeBits=0;if(!set(42,1,true) || !set(42,4,true) || !clearOwned() || fakeBits!=0)return false;
 return true;
}
#endif
