#include "health_cheats.hpp"
#include "di2_lua_bridge.hpp"
#include "hook_runtime.hpp"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace {
volatile LONG god=0,oneShot=0,target=0,ringIndex=0;
volatile LONG ring[64]{};
void* damageOriginal=nullptr;void* hudOriginal=nullptr;
bool installed=false;HealthCheatLog logger=nullptr;
void __cdecl recordHud(std::uintptr_t address){
    LONG index=InterlockedIncrement(&ringIndex);
    InterlockedExchange(&ring[unsigned(index)&63],LONG(address));
    std::uintptr_t snapshot[64];
    for(unsigned i=0;i<64;++i)snapshot[i]=std::uintptr_t(InterlockedCompareExchange(&ring[i],0,0));
    InterlockedExchange(&target,LONG(chooseHealthTarget(snapshot,64)));
}
__declspec(naked) void hudDetour(){
    __asm {
        pushfd
        pushad
        sub esp,128
        movups [esp],xmm0
        movups [esp+16],xmm1
        movups [esp+32],xmm2
        movups [esp+48],xmm3
        movups [esp+64],xmm4
        movups [esp+80],xmm5
        movups [esp+96],xmm6
        movups [esp+112],xmm7
        push eax
        call recordHud
        add esp,4
        movups xmm0,[esp]
        movups xmm1,[esp+16]
        movups xmm2,[esp+32]
        movups xmm3,[esp+48]
        movups xmm4,[esp+64]
        movups xmm5,[esp+80]
        movups xmm6,[esp+96]
        movups xmm7,[esp+112]
        add esp,128
        popad
        popfd
        jmp dword ptr [hudOriginal]
    }
}
__declspec(naked) void damageDetour(){
    __asm {
        pushfd
        cmp dword ptr [target],0
        je original
        cmp esi,dword ptr [target]
        jne otherTarget
        cmp dword ptr [god],0
        je original
        movss xmm0,dword ptr [esi+0ch]
        jmp original
    otherTarget:
        cmp dword ptr [oneShot],0
        je original
        // Negative finite float delta, excluding -0, infinities and NaNs.
        cmp dword ptr [ebp+8],080000000h
        jbe original
        cmp dword ptr [ebp+8],0ff800000h
        jae original
        xorps xmm0,xmm0
    original:
        popfd
        jmp dword ptr [damageOriginal]
    }
}
bool readHealth(std::uintptr_t address,float& current,float& maximum){
    __try{
        if(!address)return false;
        MEMORY_BASIC_INFORMATION info{};
        if(!VirtualQuery(reinterpret_cast<void*>(address),&info,sizeof(info)) || info.State!=MEM_COMMIT || info.Protect&(PAGE_NOACCESS|PAGE_GUARD) || address+16>reinterpret_cast<std::uintptr_t>(info.BaseAddress)+info.RegionSize)return false;
        current=*reinterpret_cast<float*>(address+8);maximum=*reinterpret_cast<float*>(address+12);
        return std::isfinite(current) && std::isfinite(maximum) && maximum>0 && maximum<1e7f && current>=0 && current<=maximum;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool refill(){
    __try{
        auto address=std::uintptr_t(InterlockedCompareExchange(&target,0,0));float current,maximum;
        if(!readHealth(address,current,maximum))return false;
        *reinterpret_cast<float*>(address+8)=maximum;return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void resetTarget(){
    LONG previous=InterlockedExchange(&god,0);InterlockedExchange(&target,0);
    LONG previousOneShot=InterlockedExchange(&oneShot,0);
    if(previousOneShot && logger)logger("One-shot kill OFF: health target reset for character/Lua-state change");
    if(previous && logger)logger("God Mode OFF: health target reset for character/Lua-state change");
    for(auto& entry:ring)InterlockedExchange(&entry,0);
}
bool install(){
    if(installed)return true;
    auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    if(nt->FileHeader.TimeDateStamp!=0x58544921 || nt->OptionalHeader.SizeOfImage!=0x184d000)return false;
    const unsigned char damage[]={0xf3,0x0f,0x58,0x45,0x08,0xf3,0x0f,0x10,0x4e,0x0c,0x0f,0x2f,0xc1,0x57,0xf3,0x0f,0x11,0x46,0x08};
    const unsigned char hud[]={0x85,0xc0,0x0f,0x84,0x21,0x01,0x00,0x00,0xf3,0x0f,0x10,0x40,0x08,0xf3,0x0f,0x5e,0x40,0x0c,0x0f,0x2f,0xc8};
    if(memcmp(base+0x1035d76,damage,sizeof(damage)) || memcmp(base+0xddaf66,hud,sizeof(hud))){logger("Health cheats refused: DI2 byte fingerprints differ");return false;}
    MH_STATUS status;if(!initializeHookRuntime(status))return false;
    void* damageSite=base+0x1035d7b;void* hudSite=base+0xddaf6e;
    status=MH_CreateHook(damageSite,reinterpret_cast<void*>(&damageDetour),&damageOriginal);
    if(status!=MH_OK)return false;
    status=MH_CreateHook(hudSite,reinterpret_cast<void*>(&hudDetour),&hudOriginal);
    if(status!=MH_OK){MH_RemoveHook(damageSite);return false;}
    MH_QueueEnableHook(damageSite);MH_QueueEnableHook(hudSite);status=MH_ApplyQueued();
    if(status!=MH_OK){MH_DisableHook(damageSite);MH_DisableHook(hudSite);MH_RemoveHook(damageSite);MH_RemoveHook(hudSite);return false;}
    installed=true;logger("DI2 health hooks installed at measured damage/HUD sites; no cheat enabled");return true;
}
using crabe::infrastructure::LuaCall;
int __cdecl beginTracking(void* L){bool ok=install();LuaCall::get().pushBoolean(L,ok);return 1;}
int __cdecl setGod(void* L){
    bool enable=LuaCall::get().argToBoolean(L,1);
    if(!enable){LONG previous=InterlockedExchange(&god,0);if(previous && logger)logger("God Mode OFF: explicit command");LuaCall::get().pushBoolean(L,false);return 1;}
    float current,maximum;
    bool ready=install() && readHealth(std::uintptr_t(InterlockedCompareExchange(&target,0,0)),current,maximum);
    LONG previous=InterlockedExchange(&god,ready?1:0);
    if(previous!=(ready?1:0) && logger)logger("God Mode %s: explicit command",ready?"ON":"OFF");
    if(ready)refill();LuaCall::get().pushBoolean(L,ready);return 1;
}
int __cdecl isGod(void* L){LuaCall::get().pushBoolean(L,InterlockedCompareExchange(&god,0,0)!=0);return 1;}
int __cdecl setOneShot(void* L){
    bool enable=LuaCall::get().argToBoolean(L,1);float current,maximum;
    bool ready=enable && install() && readHealth(std::uintptr_t(InterlockedCompareExchange(&target,0,0)),current,maximum);
    LONG previous=InterlockedExchange(&oneShot,ready?1:0);
    if(previous!=(ready?1:0) && logger)logger("One-shot kill %s: explicit command",ready?"ON":"OFF");
    LuaCall::get().pushBoolean(L,ready);return 1;
}
int __cdecl isOneShot(void* L){LuaCall::get().pushBoolean(L,InterlockedCompareExchange(&oneShot,0,0)!=0);return 1;}
int __cdecl refillHealth(void* L){LuaCall::get().pushBoolean(L,installed && refill());return 1;}
int __cdecl clear(void* L){resetTarget();return 0;}
int __cdecl status(void* L){
    char text[256];float current,maximum;
    if(!installed)strcpy_s(text,"Health hooks inactive. Click Track player health first.");
    else if(readHealth(std::uintptr_t(InterlockedCompareExchange(&target,0,0)),current,maximum))sprintf_s(text,"HUD health: %.1f / %.1f | God Mode %s | One-shot %s | experimental HUD target",current,maximum,god?"ON":"OFF",oneShot?"ON":"OFF");
    else strcpy_s(text,"Waiting for a dominant HUD health target. Keep the player HUD visible.");
    LuaCall::get().pushString(L,text);return 1;
}
}
std::uintptr_t chooseHealthTarget(const std::uintptr_t* values,unsigned count){
    std::uintptr_t best=0;unsigned bestCount=0,second=0;
    for(unsigned i=0;i<count;++i){if(!values[i])continue;bool seen=false;for(unsigned j=0;j<i;++j)if(values[j]==values[i])seen=true;if(seen)continue;
        unsigned score=0;for(unsigned j=0;j<count;++j)if(values[i]==values[j])++score;
        if(score>bestCount){second=bestCount;bestCount=score;best=values[i];}else if(score>second)second=score;
    }
    return bestCount>=8 && bestCount>=second*2?best:0;
}
void registerHealthCheats(void* L,HealthCheatLog log){
    logger=log;resetTarget();
    auto& lua=LuaCall::get();lua.runSnippet(L,"Crabe.Cheats=Crabe.Cheats or {}; _DI2Cheats=Crabe.Cheats");
    lua.registerNativeFunction(L,"_DI2Cheats","track",beginTracking);
    lua.registerNativeFunction(L,"_DI2Cheats","setGodMode",setGod);
    lua.registerNativeFunction(L,"_DI2Cheats","isGodMode",isGod);
    lua.registerNativeFunction(L,"_DI2Cheats","setOneShot",setOneShot);
    lua.registerNativeFunction(L,"_DI2Cheats","isOneShot",isOneShot);
    lua.registerNativeFunction(L,"_DI2Cheats","refillHealth",refillHealth);
    lua.registerNativeFunction(L,"_DI2Cheats","clearTarget",clear);
    lua.registerNativeFunction(L,"_DI2Cheats","status",status);
}
#ifdef DI2_HEALTH_CHEATS_TEST
__declspec(naked) void damageFixture(float delta,float* component){
 __asm{
  push ebp
  mov ebp,esp
  push esi
  mov esi,[ebp+12]
  movss xmm0,[esi+8]
  addss xmm0,[ebp+8]
  movss xmm1,[esi+12]
  movss [esi+8],xmm0
  pop esi
  pop ebp
  ret
 }
}
__declspec(naked) void hudFixture(float* component){
 __asm{
  push ebp
  mov ebp,esp
  mov eax,[ebp+8]
  movss xmm0,[eax+8]
  divss xmm0,[eax+12]
  pop ebp
  ret
 }
}
bool testHealthDetours(){
 MH_STATUS status;if(!initializeHookRuntime(status))return false;
 auto find=[](unsigned char* code,const unsigned char* bytes,size_t length)->void*{
  for(unsigned i=0;i<80;++i)if(!memcmp(code+i,bytes,length))return code+i;return nullptr;
 };
 const unsigned char damage[]={0xf3,0x0f,0x10,0x4e,0x0c};
 const unsigned char hud[]={0xf3,0x0f,0x10,0x40,0x08};
 auto d=find(reinterpret_cast<unsigned char*>(&damageFixture),damage,5);
 auto h=find(reinterpret_cast<unsigned char*>(&hudFixture),hud,5);
 if(!d || !h)return false;
 if(MH_CreateHook(d,reinterpret_cast<void*>(&damageDetour),&damageOriginal)!=MH_OK)return false;
 if(MH_CreateHook(h,reinterpret_cast<void*>(&hudDetour),&hudOriginal)!=MH_OK)return false;
 MH_EnableHook(d);MH_EnableHook(h);
 float hero[4]={0,0,40,100},npc[4]={0,0,30,100};
 resetTarget();
 for(unsigned i=0;i<16;++i)hudFixture(hero);
 bool pass=std::uintptr_t(InterlockedCompareExchange(&target,0,0))==reinterpret_cast<std::uintptr_t>(hero);
 damageFixture(-10,hero);pass=pass && hero[2]==30;
 InterlockedExchange(&god,1);damageFixture(-10,hero);pass=pass && hero[2]==100;
 damageFixture(-10,npc);pass=pass && npc[2]==20;
 InterlockedExchange(&god,0);damageFixture(-15,hero);pass=pass && hero[2]==85;
 pass=pass && refill() && hero[2]==100;
 InterlockedExchange(&oneShot,1);npc[2]=50;
 damageFixture(-1,npc);pass=pass && npc[2]==0;
 damageFixture(-1,hero);pass=pass && hero[2]==99;
 npc[2]=20;damageFixture(5,npc);pass=pass && npc[2]==25;
 damageFixture(-0.0f,npc);pass=pass && npc[2]==25;
 damageFixture(0.0f,npc);pass=pass && npc[2]==25;
 InterlockedExchange(&oneShot,0);damageFixture(-1,npc);pass=pass && npc[2]==24;
 resetTarget();pass=pass && !refill();
 InterlockedExchange(&oneShot,1);damageFixture(-1,npc);pass=pass && npc[2]==23;
 resetTarget();
 MH_DisableHook(d);MH_DisableHook(h);MH_RemoveHook(d);MH_RemoveHook(h);return pass;
}
#endif
