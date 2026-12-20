#include <windows.h>
#ifdef CRABELOADER_ENABLE_DI2
#include "loader/backend.hpp"
#endif
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include "candidates.h"
#include <MinHook.h>
#include "hook_runtime.hpp"
#include "inventory.h"
#include "d3d9_backend.hpp"
#include <imgui.h>
#include <deque>
#include <string>
#include <vector>
#include "di2_lua_bridge.hpp"
#include "presentation/draw_buffer.hpp"
#include "presentation/imgui_bindings.hpp"
#include "ui_runtime.h"
#include "mod_catalog.hpp"
#include "vfs.hpp"
#include "audio_browser.hpp"
#include "audio_profiles.hpp"
#include "input_capture.hpp"
#include "engine_assets.hpp"
#include <set>
#include "health_cheats.hpp"
#include "actor_states.hpp"
#include "script_patches.hpp"
#include "spawn_undo.hpp"
#include <memory>
#include <map>
static wchar_t logPath[MAX_PATH];
static volatile LONG started=0;
static SRWLOCK logLock=SRWLOCK_INIT;
static std::deque<std::string> screenLog;
static void log(const char* format, ...) {
    AcquireSRWLockExclusive(&logLock);
    FILE* f=nullptr; if (_wfopen_s(&f,logPath,L"a") || !f) {ReleaseSRWLockExclusive(&logLock);return;}
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f,"[%02u:%02u:%02u] ",t.wHour,t.wMinute,t.wSecond);
    char message[4096];va_list args;va_start(args,format);vsnprintf(message,sizeof(message),format,args);va_end(args);
    fputs(message,f);screenLog.emplace_back(message);if(screenLog.size()>500)screenLog.pop_front();
    fputc('\n',f);fclose(f);
    ReleaseSRWLockExclusive(&logLock);
}
static bool readable(const void* p,size_t size);
using Pcall=int(__cdecl*)(void*,int,int,int);
using LoadBuffer=int(__cdecl*)(void*,const char*,size_t,const char*);
using GetTop=int(__cdecl*)(void*);
using SetTop=void(__cdecl*)(void*,int);
using ToString=const char*(__cdecl*)(void*,int,size_t*);
static Pcall originalPcall=nullptr;
static LoadBuffer loadBuffer=nullptr;
static GetTop getTop=nullptr;
static SetTop setTop=nullptr;
static ToString toString=nullptr;
static SRWLOCK stateLock=SRWLOCK_INIT;
struct StateRecord {void* pointer; ULONGLONG nextCheck; bool gameplay; bool inventory; bool ui;};
static StateRecord states[2048]{};
static unsigned stateCount=0;
static bool renderingReady=false;
static bool bridgeReady=false;
static SRWLOCK commandLock=SRWLOCK_INIT,scriptUiLock=SRWLOCK_INIT;
static std::deque<std::string> consoleCommands;
static void* activeUiState=nullptr;
static ULONGLONG lastUiTick=0;
static void drawD3D9Overlay() {
    ImGui::SetNextWindowPos(ImVec2(15,15),ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(760,480),ImGuiCond_FirstUseEver);
    ImGui::Begin("CrabeLoader 2.0 - D3D9 backend test (F5)");
    if(ImGui::BeginTabBar("CrabeTabs")) {
        if(ImGui::BeginTabItem("Main")) {
            ImGui::TextUnformatted("Disney Infinity 2.0 Gold - Direct3D 9");
            ImGui::Text("ImGui: %.1f FPS",ImGui::GetIO().Framerate);
            ImGui::TextUnformatted("F10: save PNG screenshot to the game's screenshots folder");
            ImGui::Text("DirectInput menu capture: %s",di2InputCaptureReady()?"ready":"unavailable (check log)");
            ImGui::Text("F6 mouse mode: %s",crabe::presentation::d3d9::mouseInteractive()?"MENU - free pointer":"GAME - normal camera/control");
            AcquireSRWLockShared(&stateLock);unsigned observed=stateCount;ReleaseSRWLockShared(&stateLock);
            ImGui::Text("Observed Lua states: %u",observed);
            ImGui::Separator();
            ImGui::TextWrapped("Lua console and recorded onDraw UI are connected. VFS file overrides and conflict diagnostics are available in the VFS tab.");
            ImGui::TextWrapped("Try dragging this window, switching tabs, resizing/changing resolution, and Alt-Tab. Press F5 to close.");
            ImGui::TextWrapped("Window-message input capture is active. DirectInput keyboard/mouse capture is enabled in menu mode; F6 restores game input.");
            ImGui::EndTabItem();
        }
        if(ImGui::BeginTabItem("Console")) {
            std::vector<std::string> snapshot;
            AcquireSRWLockShared(&logLock);snapshot.assign(screenLog.begin(),screenLog.end());ReleaseSRWLockShared(&logLock);
            ImGui::TextUnformatted("Lua console - Enter queues code on the active gameplay script thread");
            ImGui::BeginChild("Log",ImVec2(0,-ImGui::GetFrameHeightWithSpacing()),true,ImGuiWindowFlags_HorizontalScrollbar);
            for(const auto& line:snapshot)ImGui::TextUnformatted(line.c_str());
            ImGui::EndChild();
            static char input[4096]{};
            if(ImGui::InputText("Lua command",input,sizeof(input),ImGuiInputTextFlags_EnterReturnsTrue) && input[0]) {
                AcquireSRWLockExclusive(&commandLock);
                if(consoleCommands.size()<16){consoleCommands.emplace_back(input);input[0]=0;}
                ReleaseSRWLockExclusive(&commandLock);
            }
            ImGui::EndTabItem();
        }
        if(ImGui::BeginTabItem("VFS")) {
            drawDi2Vfs();
            ImGui::EndTabItem();
        }
        if(ImGui::BeginTabItem("Audio")) { di2audio::draw(); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
    ImGui::End();
    crabe::presentation::DrawBuffer::get().replay();
}
static std::vector<Di2Mod> installedMods;
static std::vector<Di2ScriptPatch> scriptPatches;
static Di2PatchApi patchApi{};
static bool patchHooksReady=false;
static thread_local std::unique_ptr<Di2PatchTracker> patchTracker;
using LoadFile=int(__cdecl*)(void*,const char*);
static LoadFile originalLoadFile=nullptr;
static SRWLOCK patchStatusLock=SRWLOCK_INIT;
static std::map<std::string,unsigned> patchApplications;
static Di2PatchTracker& tracker(){if(!patchTracker)patchTracker=std::make_unique<Di2PatchTracker>(patchApi);return *patchTracker;}
static int __cdecl onLoadBuffer(void* L,const char* bytes,size_t size,const char* name){
    int status=loadBuffer(L,bytes,size,name);
    if(!status && patchHooksReady)tracker().loaded(L,bytes,size,name,scriptPatches);
    return status;
}
static int __cdecl onLoadFile(void* L,const char* name){
    int status=originalLoadFile(L,name);
    if(!status && patchHooksReady)tracker().loaded(L,nullptr,0,name,scriptPatches);
    return status;
}
static int __cdecl luaPatchesReady(void* L){
    auto& lua=crabe::infrastructure::LuaCall::get();const char* owner=lua.argToString(L,1);bool found=false,ready=true;
    AcquireSRWLockShared(&patchStatusLock);
    for(const auto& mod:installedMods)if(owner && mod.id==owner){found=true;for(const auto& patch:mod.patches){auto it=patchApplications.find(patch.owner+"\n"+patch.chunk);if(!patchHooksReady || it==patchApplications.end() || !it->second)ready=false;}break;}
    ReleaseSRWLockShared(&patchStatusLock);lua.pushBoolean(L,found && ready);return 1;
}
static std::string quoteLua(const std::string& text) {
    std::string out="'";for(unsigned char c:text){char escaped[5];snprintf(escaped,sizeof(escaped),"\\%03u",unsigned(c));out+=escaped;}return out+"'";
}
static int __cdecl luaWrite(void* L){const char* text=toString(L,1,nullptr);log("MOD: %s",text?text:"<non-string>");return 0;}
static thread_local bool injecting=false;
static void tickScriptUi(void* L) {
    const auto now=GetTickCount64();bool eligible=false;
    AcquireSRWLockExclusive(&stateLock);
    for(unsigned i=0;i<stateCount;++i)if(states[i].pointer==L && states[i].ui) {
        if((activeUiState==L || now-lastUiTick>1000) && now-lastUiTick>=33) {
            activeUiState=L;lastUiTick=now;eligible=true;
        }
        break;
    }
    ReleaseSRWLockExclusive(&stateLock);
    if(!eligible || !TryAcquireSRWLockExclusive(&scriptUiLock))return;
    injecting=true;const int top=getTop(L);
    std::vector<std::string> commands;
    AcquireSRWLockExclusive(&commandLock);
    for(unsigned i=0;i<4 && !consoleCommands.empty();++i){commands.push_back(std::move(consoleCommands.front()));consoleCommands.pop_front();}
    ReleaseSRWLockExclusive(&commandLock);
    for(const auto& code:commands) {
        int status=loadBuffer(L,code.data(),code.size(),"@di2_console");
        if(!status)status=originalPcall(L,0,-1,0);
        log("CONSOLE state=%p command=%s status=%d",L,code.c_str(),status);
        const int end=getTop(L);
        for(int index=top+1;index<=end && index<=top+6;++index) {
            const char* value=toString(L,index,nullptr);log("  = %s",value?value:"<non-string value>");
        }
        setTop(L,top);
    }
    {
        const char update[]="return Crabe._di2Update()";
        int status=loadBuffer(L,update,sizeof(update)-1,"@di2_onUpdate");
        if(!status)status=originalPcall(L,0,1,0);
        const char* result=toString(L,-1,nullptr);
        if(status || (result && result[0]))log("onUpdate state=%p status=%d detail=%s",L,status,result?result:"<unavailable>");
        setTop(L,top);
    }
    if(crabe::presentation::d3d9::visible()) {
        auto& buffer=crabe::presentation::DrawBuffer::get();buffer.beginFrame();
        const char code[]="return Crabe._di2Draw()";
        int status=loadBuffer(L,code,sizeof(code)-1,"@di2_onDraw");
        if(!status)status=originalPcall(L,0,1,0);
        const char* result=toString(L,-1,nullptr);
        if(status || (result && result[0]))log("onDraw state=%p status=%d detail=%s",L,status,result?result:"<unavailable>");
        setTop(L,top);buffer.endFrame();
    }
    injecting=false;ReleaseSRWLockExclusive(&scriptUiLock);
}
static volatile LONG inventorySequence=0;
static bool dumpInventory(void* L,bool gameplay,bool reset) {
    const int top=getTop(L);
    if(reset) {
        const char code[]="if debug and debug.getregistry then debug.getregistry().__DI2_readonly_inventory_v7=nil end";
        int resetStatus=loadBuffer(L,code,sizeof(code)-1,"@di2_inventory_reset");
        if(!resetStatus)resetStatus=originalPcall(L,0,0,0);
        setTop(L,top);
    }
    int status=loadBuffer(L,inventoryScript,sizeof(inventoryScript)-1,"@di2_readonly_inventory");
    if(!status)status=originalPcall(L,0,1,0);
    size_t size=0;const char* text=toString(L,-1,&size);
    bool saved=false;
    bool complete=false;
    if(!status && text && size>=17 && !memcmp(text,"DI2_LUA_INVENTORY",17)) {
        wchar_t folder[MAX_PATH];wcscpy_s(folder,logPath);auto slash=wcsrchr(folder,L'\\');
        if(slash) {
            wcscpy_s(slash+1,MAX_PATH-(slash+1-folder),L"di2-lua-dumps");
            CreateDirectoryW(folder,nullptr);
            SYSTEMTIME t;GetLocalTime(&t);wchar_t file[MAX_PATH];
            swprintf_s(file,L"%s\\%04u%02u%02u-%02u%02u%02u-p%lu-%ld-%p-%s.txt",folder,t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,GetCurrentProcessId(),InterlockedIncrement(&inventorySequence),L,gameplay?L"gameplay":L"initial");
            FILE* output=nullptr;
            if(!_wfopen_s(&output,file,L"wb") && output) {
                saved=fwrite(text,1,size,output)==size;fclose(output);
                complete=saved && strstr(text,"\nSTATUS\tcomplete")!=nullptr;
                log("LUA INVENTORY state=%p gameplay=%d saved=%d bytes=%u file=%ls",L,gameplay,saved,unsigned(size),file);
                if(complete)log("LUA INVENTORY COMPLETE state=%p gameplay=%d",L,gameplay);
            } else log("LUA INVENTORY could not create output file state=%p",L);
        }
    } else if(status)log("LUA INVENTORY error state=%p status=%d detail=%.200s",L,status,text?text:"<unavailable>");
    setTop(L,top);return complete;
}
static int claimState(void* L,bool& first) {
    const auto now=GetTickCount64();
    AcquireSRWLockExclusive(&stateLock);
    for(unsigned i=0;i<stateCount;++i)if(states[i].pointer==L){
        bool due=(!states[i].gameplay || !states[i].inventory) && now>=states[i].nextCheck;
        if(due)states[i].nextCheck=now+(states[i].inventory?1000:25);
        ReleaseSRWLockExclusive(&stateLock);first=false;return due?int(i):-1;
    }
    if(stateCount==2048){ReleaseSRWLockExclusive(&stateLock);return -1;}
    unsigned index=stateCount++;states[index]={L,now+1000,false,false};
    ReleaseSRWLockExclusive(&stateLock);first=true;return int(index);
}
static int __cdecl onPcall(void* L,int args,int results,int errorFunction) {
    auto patches=(!injecting && patchHooksReady)?tracker().take(L,args):std::vector<Di2ScriptPatch>{};
    const int status=originalPcall(L,args,results,errorFunction);
    if(L==activeUiState)di2audio::tick();
    if(!status && !patches.empty()){
        const int saved=getTop(L);bool previous=injecting;injecting=true;
        for(const auto& patch:patches){
            const std::string wrapped="local ok,detail=(function()\n"+patch.source+"\nend)();return ok == true,detail";
            int result=loadBuffer(L,wrapped.data(),wrapped.size(),patch.chunk.c_str());
            if(!result && !tracker().useEnvironment(L,-1,patch)){
                log("MOD PATCH %s environment could not be attached",patch.owner.c_str());setTop(L,saved);continue;
            }
            if(!result)result=originalPcall(L,0,2,0);
            bool applied=!result && crabe::infrastructure::LuaCall::get().api.toboolean(L,-2);
            const char* detail=toString(L,-1,nullptr);
            log("MOD PATCH %s %s status=%d applied=%d detail=%s",patch.owner.c_str(),patch.chunk.c_str(),result,applied,detail?detail:"<none>");
            if(applied){AcquireSRWLockExclusive(&patchStatusLock);++patchApplications[patch.owner+"\n"+patch.chunk];ReleaseSRWLockExclusive(&patchStatusLock);}
            setTop(L,saved);
        }
        injecting=previous;
    }
    if(!patches.empty())tracker().complete(L,patches);
    if(status || injecting)return status;
    tickScriptUi(L);
    bool first=false;int index=claimState(L,first);if(index<0)return status;
    injecting=true;
    const int top=getTop(L);
    const char detection[]="if UI_GetSparks and Players_GetHostPlayerID then return 'native-gameplay' end if UI_GetSparks then return 'sparks-only' end if Players_GetHostPlayerID then return 'player-only' end return 'not-ready'";
    int detected=loadBuffer(L,detection,sizeof(detection)-1,"@di2_native_state_check");
    if(!detected)detected=originalPcall(L,0,1,0);
    const char* kind=toString(L,-1,nullptr);
    const bool gameplay=!detected && kind && !strcmp(kind,"native-gameplay");
    AcquireSRWLockShared(&stateLock);
    const bool becameGameplay=gameplay && !states[index].gameplay;
    const bool needsInventory=!states[index].inventory;
    ReleaseSRWLockShared(&stateLock);
    if(first || becameGameplay || detected)log("NATIVE STATE state=%p kind=%s status=%d first=%d",L,kind?kind:"<unavailable>",detected,first);
    if(gameplay){AcquireSRWLockExclusive(&stateLock);states[index].gameplay=true;ReleaseSRWLockExclusive(&stateLock);}
    setTop(L,top);
    if(becameGameplay && bridgeReady) {
        crabe::presentation::ImGuiBindings::registerBindings(L);
        crabe::infrastructure::LuaCall::get().registerNativeFunction(L,"Crabe","write",luaWrite);
        bool ready=crabe::infrastructure::LuaCall::get().runSnippet(L,uiRuntime);
        if(ready){
            registerHealthCheats(L,log);registerActorStates(L,log);
            registerDi2SpawnUndo(L);
            auto& lua=crabe::infrastructure::LuaCall::get();
            lua.runSnippet(L,"Crabe.Patches={};_DI2Patches=Crabe.Patches");
            lua.registerNativeFunction(L,"_DI2Patches","ready",luaPatchesReady);
        }
        AcquireSRWLockExclusive(&stateLock);states[index].ui=ready;if(ready)activeUiState=L;ReleaseSRWLockExclusive(&stateLock);
        log("Lua UI lifecycle state=%p ready=%d (script-thread recording)",L,ready);
    }
    if(needsInventory || becameGameplay) {
        bool complete=dumpInventory(L,gameplay,becameGameplay);
        AcquireSRWLockExclusive(&stateLock);states[index].inventory=complete;ReleaseSRWLockExclusive(&stateLock);
    }
    if(!first && !becameGameplay){injecting=false;return status;}
    const char snippet[]="return 'DI2 Lua injection OK', 6 * 7";
    int test=loadBuffer(L,snippet,sizeof(snippet)-1,"@di2_probe_smoke_test");
    if(!test)test=originalPcall(L,0,2,0);
    if(!test) {
        const char* message=toString(L,-2,nullptr);
        const char* answer=toString(L,-1,nullptr);
        log("LUA SMOKE TEST state=%p message=%s answer=%s result=%s",L,message?message:"<null>",answer?answer:"<null>",
            message && answer && !strcmp(message,"DI2 Lua injection OK") && !strcmp(answer,"42") ? "PASS":"UNEXPECTED");
    } else {
        const char* error=toString(L,-1,nullptr);
        log("LUA SMOKE TEST state=%p failed status=%d error=%s",L,test,error?error:"<unavailable>");
    }
    setTop(L,top);
    log("Lua stack restored state=%p before=%d after=%d",L,top,getTop(L));
    if(becameGameplay && bridgeReady) {
        std::string catalog="Crabe._di2Catalog={";
        for(const auto& mod:installedMods)catalog+="{id="+quoteLua(mod.id)+",name="+quoteLua(mod.name)+"},";
        catalog+="}";crabe::infrastructure::LuaCall::get().runSnippet(L,catalog);
        std::set<std::string> loaded;
        for(const auto& mod:installedMods) {
            bool missing=false;for(const auto& id:mod.dependencies)if(!loaded.contains(id))missing=true;
            if(missing){log("MOD SKIP %s: dependency failed in state %p",mod.id.c_str(),L);continue;}
            const std::string begin="Crabe.VirtualReader._begin("+quoteLua(mod.id)+")";
            int modStatus=loadBuffer(L,begin.data(),begin.size(),"@di2_character_begin");
            if(!modStatus)modStatus=originalPcall(L,0,0,0);
            for(const auto& file:mod.characters) {
                if(modStatus)break;
                modStatus=loadBuffer(L,file.source.data(),file.source.size(),file.chunk.c_str());
                if(!modStatus)modStatus=originalPcall(L,0,0,0);
            }
            if(!modStatus)modStatus=loadBuffer(L,mod.source.data(),mod.source.size(),mod.chunk.c_str());
            if(!modStatus)modStatus=originalPcall(L,0,1,0);
            if(!modStatus) {
                setTop(L,top);
                const char commit[]="return Crabe.VirtualReader._commit()";
                modStatus=loadBuffer(L,commit,sizeof(commit)-1,"@di2_character_commit");
                if(!modStatus)modStatus=originalPcall(L,0,1,0);
            }
            const char* result=toString(L,-1,nullptr);
            log("MOD LOAD %s state=%p status=%d result=%s",mod.id.c_str(),L,modStatus,result?result:"<no string result>");
            if(!modStatus)loaded.insert(mod.id);
            else {
                setTop(L,top);
                crabe::infrastructure::LuaCall::get().runSnippet(L,"Crabe.VirtualReader._rollback()");
            }
            setTop(L,top);
        }
    }
    injecting=false;return status;
}
static void installLuaProbe() {
    auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    const char* required[]={"lua_pcall","luaL_loadbuffer","lua_gettop","lua_settop","lua_tolstring"};
    void* addresses[5]{};
    for(unsigned i=0;i<5;++i) {
        unsigned count=0;
        for(const auto& c:candidates)if(!strcmp(c.name,required[i])) {
            ++count;auto p=base+c.rva;
            if(!readable(p,16) || memcmp(p,c.bytes,16)){log("Lua hook refused: fingerprint mismatch %s",required[i]);return;}
            addresses[i]=p;
        }
        if(count!=1){log("Lua hook refused: ambiguous/missing %s",required[i]);return;}
    }
    loadBuffer=reinterpret_cast<LoadBuffer>(addresses[1]);getTop=reinterpret_cast<GetTop>(addresses[2]);
    setTop=reinterpret_cast<SetTop>(addresses[3]);toString=reinterpret_cast<ToString>(addresses[4]);
    MH_STATUS result;
    if(!initializeHookRuntime(result)){log("MinHook initialize failed: %d",result);return;}
    result=MH_CreateHook(addresses[0],reinterpret_cast<void*>(&onPcall),reinterpret_cast<void**>(&originalPcall));
    if(result==MH_OK)result=MH_EnableHook(addresses[0]);
    log("Lua pcall probe hook install status=%d (0=success). Awaiting native Lua execution.",result);
    if(result!=MH_OK)return;
    auto& api=crabe::infrastructure::LuaCall::get().api;
    api.gettop=getTop;api.settop=setTop;api.tostring=toString;api.loadbuffer=loadBuffer;api.pcall=originalPcall;api.log=&log;
    // The second pushlstring candidate is the real API body. Its entry bytes
    // match the known 3.0 implementation; the other candidate is lua_settop.
    for(const auto& c:candidates) {
        auto p=base+c.rva;
        if(!readable(p,16) || (!strcmp(c.name,"lua_pcall")) || memcmp(p,c.bytes,16))continue;
        if(!strcmp(c.name,"lua_isnumber"))api.isnumber=reinterpret_cast<decltype(api.isnumber)>(p);
        if(!strcmp(c.name,"lua_tonumber"))api.tonumber=reinterpret_cast<decltype(api.tonumber)>(p);
        if(!strcmp(c.name,"lua_toboolean"))api.toboolean=reinterpret_cast<decltype(api.toboolean)>(p);
        if(!strcmp(c.name,"lua_pushnumber"))api.pushnumber=reinterpret_cast<decltype(api.pushnumber)>(p);
        if(!strcmp(c.name,"lua_pushboolean"))api.pushboolean=reinterpret_cast<decltype(api.pushboolean)>(p);
        if(!strcmp(c.name,"lua_pushlstring") && c.rva==0x69b40)api.pushstring=reinterpret_cast<decltype(api.pushstring)>(p);
        if(!strcmp(c.name,"lua_pushcclosure"))api.pushclosure=reinterpret_cast<decltype(api.pushclosure)>(p);
        if(!strcmp(c.name,"lua_getfield"))api.getfield=reinterpret_cast<decltype(api.getfield)>(p);
        if(!strcmp(c.name,"lua_rawset"))api.rawset=reinterpret_cast<decltype(api.rawset)>(p);
    }
    bridgeReady=api.isnumber && api.tonumber && api.toboolean && api.pushnumber && api.pushboolean && api.pushstring && api.pushclosure && api.getfield && api.rawset;
    log("Lua UI bridge APIs fingerprint-checked: ready=%d",bridgeReady);
    if(!bridgeReady || scriptPatches.empty())return;
    void* fileAddress=nullptr;
    patchApi.gettop=getTop;patchApi.settop=setTop;patchApi.getfield=api.getfield;patchApi.pushstring=api.pushstring;patchApi.rawset=api.rawset;
    for(const auto& c:candidates){
        auto address=base+c.rva;if(!readable(address,16) || memcmp(address,c.bytes,16))continue;
        if(!strcmp(c.name,"luaL_loadfile"))fileAddress=address;
        if(!strcmp(c.name,"lua_pushvalue"))patchApi.pushvalue=reinterpret_cast<decltype(patchApi.pushvalue)>(address);
        if(!strcmp(c.name,"lua_pushnil"))patchApi.pushnil=reinterpret_cast<decltype(patchApi.pushnil)>(address);
        if(!strcmp(c.name,"lua_rawequal") && c.rva==0x69730)patchApi.rawequal=reinterpret_cast<decltype(patchApi.rawequal)>(address);
        if(!strcmp(c.name,"lua_getfenv"))patchApi.getfenv=reinterpret_cast<decltype(patchApi.getfenv)>(address);
        if(!strcmp(c.name,"lua_setfenv"))patchApi.setfenv=reinterpret_cast<decltype(patchApi.setfenv)>(address);
    }
    if(!fileAddress || !patchApi.pushvalue || !patchApi.pushnil || !patchApi.rawequal || !patchApi.getfenv || !patchApi.setfenv){log("MOD PATCH hooks refused: missing measured Lua API");return;}
    LoadBuffer trampoline=nullptr;
    auto bufferStatus=MH_CreateHook(addresses[1],reinterpret_cast<void*>(&onLoadBuffer),reinterpret_cast<void**>(&trampoline));
    auto fileStatus=bufferStatus==MH_OK?MH_CreateHook(fileAddress,reinterpret_cast<void*>(&onLoadFile),reinterpret_cast<void**>(&originalLoadFile)):MH_ERROR_NOT_CREATED;
    if(bufferStatus==MH_OK && fileStatus==MH_OK){
        loadBuffer=trampoline;api.loadbuffer=loadBuffer;
        auto enabledBuffer=MH_EnableHook(addresses[1]);auto enabledFile=MH_EnableHook(fileAddress);
        patchHooksReady=enabledBuffer==MH_OK && enabledFile==MH_OK;
        if(!patchHooksReady){MH_DisableHook(addresses[1]);MH_DisableHook(fileAddress);}
    }
    log("MOD PATCH hooks ready=%d buffer=%d file=%d declarations=%u",patchHooksReady,bufferStatus,fileStatus,unsigned(scriptPatches.size()));
}
static void readExampleMod() {
    try {
        installedMods=discoverDi2Mods(std::filesystem::path(logPath).parent_path()/"mods",log);
        for(const auto& mod:installedMods)for(const auto& patch:mod.patches)scriptPatches.push_back(patch);
        log("Manifest mod discovery ready: %u compatible optional mods",unsigned(installedMods.size()));
    } catch(const std::exception& e){log("Mod discovery failed: %s",e.what());}
}
static bool readable(const void* p, size_t size) {
    MEMORY_BASIC_INFORMATION m{};
    return VirtualQuery(p,&m,sizeof(m)) && m.State==MEM_COMMIT && !(m.Protect&(PAGE_NOACCESS|PAGE_GUARD)) &&
        reinterpret_cast<uintptr_t>(p)+size<=reinterpret_cast<uintptr_t>(m.BaseAddress)+m.RegionSize;
}
static void skipIntro() {
    auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
    if(nt->FileHeader.TimeDateStamp!=0x58544921 || nt->OptionalHeader.SizeOfImage!=0x184d000) {
        log("Intro skip refused: wrong executable profile.");return;
    }
    // Skip the three-movie loop; retain movie-system setup, teardown and saved flags.
    const unsigned char before[]={0x88,0x5c,0x24,0x0a,0x33,0xf6,0x8b,0xff};
    const unsigned char cleanup[]={0x8d,0x4c,0x24,0x0c,0xe8,0xe5,0x3e,0x63,0xff};
    auto site=base+0xc8ddfc;
    if(!readable(site-4,sizeof(before)) || !readable(base+0xc8de62,sizeof(cleanup)) ||
       memcmp(site-4,before,sizeof(before)) || memcmp(base+0xc8de62,cleanup,sizeof(cleanup))) {
        log("Intro skip refused: instruction fingerprints differ.");return;
    }
    DWORD old=0;
    if(!VirtualProtect(site,4,PAGE_EXECUTE_READWRITE,&old)) {
        log("Intro skip failed: VirtualProtect error %lu",GetLastError());return;
    }
    const unsigned char patch[]={0xeb,0x64,0x90,0x90};
    memcpy(site,patch,4);
    DWORD ignored=0;VirtualProtect(site,4,old,&ignored);
    FlushInstructionCache(GetCurrentProcess(),site,4);
    log("Intro skip applied: RVA 00C8DDFC -> 00C8DE62 (three startup movies; memory only).");
}
static DWORD WINAPI probe(void*) {
    auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    if (!readable(base,sizeof(IMAGE_DOS_HEADER)))return 0;
    auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
    log("DI2 diagnostic ASI v0.25 + engine asset VFS; base=%p timestamp=%08lX image=%08lX",base,nt->FileHeader.TimeDateStamp,nt->OptionalHeader.SizeOfImage);
    if(nt->FileHeader.TimeDateStamp!=0x58544921 || nt->OptionalHeader.SizeOfImage!=0x184d000) {
        log("REFUSED: executable does not match measured DI2 build. No hooks installed.");return 0;
    }
    unsigned matched=0;
    for(const auto& c:candidates) {
        const auto p=base+c.rva;
        bool ok=readable(p,16) && memcmp(p,c.bytes,16)==0;
        log("Lua candidate %-20s RVA=%08lX address=%p fingerprint=%s",c.name,c.rva,p,ok?"MATCH":"MISMATCH");
        matched+=ok;
    }
    log("Lua fingerprints after hook: %u/%u; lua_pcall mismatch is expected if its detour installed. Other ambiguous candidates unused.",matched,unsigned(sizeof(candidates)/sizeof(candidates[0])));
    for(unsigned tick=0;tick<=600;++tick) {
        unsigned second=tick/10;
        if(tick%10==0 && (second==0 || second==5 || second==15 || second==30 || second==60)) {
            log("Runtime modules t=%us: d3d9=%p d3d11=%p dxgi=%p dinput8=%p fmodex=%p",second,
                GetModuleHandleW(L"d3d9.dll"),GetModuleHandleW(L"d3d11.dll"),GetModuleHandleW(L"dxgi.dll"),GetModuleHandleW(L"dinput8.dll"),GetModuleHandleW(L"fmodex.dll"));
        }
        if(tick<600)Sleep(100);
    }
    if(!renderingReady)log("D3D9 backend disabled after startup discovery failure; no retry loop.");
    log("Probe completed. Intro skip and Lua pcall detour active; executable/assets/saves on disk untouched.");return 0;
}
#ifdef CRABELOADER_ENABLE_DI2
void crabe::loader::Di2Backend::initialize(HMODULE plugin, HMODULE host) {
    if (!plugin || host != GetModuleHandleW(nullptr)) return;
    HMODULE pinned{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&Di2Backend::initialize), &pinned)) return;
#else
extern "C" __declspec(dllexport) void __cdecl CrabeLoaderBootstrap() {
#endif
    if(InterlockedCompareExchange(&started,1,0))return;
    GetModuleFileNameW(nullptr,logPath,MAX_PATH);
    auto slash=wcsrchr(logPath,L'\\');if(!slash)return;
    wcscpy_s(slash+1,MAX_PATH-(slash+1-logPath),L"di2-probe.log");
    log("Bootstrap export called; starting diagnostic worker.");
    skipIntro();
    readExampleMod();
    auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    if(nt->FileHeader.TimeDateStamp==0x58544921 && nt->OptionalHeader.SizeOfImage==0x184d000) {
        installDi2AudioProfiles(installedMods,log);
        installDi2InputCapture(&crabe::presentation::d3d9::gameInputCaptured,log);
        setDi2FileObserver(&di2audio::observeFile);
        installDi2Vfs(std::filesystem::path(logPath).parent_path(),installedMods,log);
        #ifdef CRABELOADER_ENABLE_DI2
        prepareDi2Vao(installedMods,log);
        #endif
        installDi2EngineAssets(std::filesystem::path(logPath).parent_path(),log);
        installDi2SpawnUndo(base,log);
        // Bootstrap runs before the game's entry point. Discover once now,
        // before its exclusive fullscreen device can prevent temporary creation.
        renderingReady=crabe::presentation::d3d9::initialize(&log,&drawD3D9Overlay);
        if(!renderingReady)log("D3D9 early discovery failed; renderer stays disabled for this launch.");
        installLuaProbe();
    }
    HANDLE thread=CreateThread(nullptr,0,probe,nullptr,0,nullptr);
    if(thread)CloseHandle(thread);else log("Worker failed: %lu",GetLastError());
}


#ifndef CRABELOADER_ENABLE_DI2
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH)DisableThreadLibraryCalls(instance);
    return TRUE;
}
#endif
