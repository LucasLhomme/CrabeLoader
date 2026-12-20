#include "engine_assets.hpp"
#include "engine_asset_profile.hpp"
#include "vfs.hpp"
#include "hook_runtime.hpp"
#include <windows.h>
#include <imgui.h>
#include <atomic>
#ifdef CRABELOADER_ENABLE_DI2
#include "vao/registry.hpp"
#include <intrin.h>
#include <fstream>
#include "vao/requests.hpp"
extern crabe::vao::Requests requests85;
bool verified84(void*,unsigned,unsigned,unsigned);
#include <cstring>
#include "vao_context.hpp"
#endif
namespace {
Di2AssetLoad original=nullptr;Di2AssetAlloc allocator=nullptr;Di2ModLog logger=nullptr;
bool active=false,probe=false;
#ifdef CRABELOADER_ENABLE_DI2
crabe::vao::Registry vaoRegistry;
bool vaoProbe=false;
crabe::vao::Registry stock82;
std::atomic<bool> armed83{false};
constexpr char archive82[]="assets/presentation/presentation.zip";
constexpr char member82[]="virtualreaderdata.lua";
void test83(void* result,unsigned length,void* caller,std::uintptr_t tag){
 if(!armed83.load())return;
 auto entry=stock82.resolve(archive82,member82);
 auto rva=reinterpret_cast<std::uintptr_t>(caller)-reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
 MEMORY_BASIC_INFORMATION info{};
 auto addr=reinterpret_cast<std::uintptr_t>(result);
 if(!entry || !result || !di2VaoRequest || length!=181179 || tag!=128 || rva!=0xe3d39b ||
    entry->bytes.size()!=length || entry->hash!="6df052759f279b700ddc21d7b586783b07f5e82c09f2cb3742cc51f7f68eb460" ||
    !VirtualQuery(result,&info,sizeof info) || info.State!=MEM_COMMIT || info.Protect!=PAGE_READWRITE ||
    info.RegionSize<length || addr-reinterpret_cast<std::uintptr_t>(info.BaseAddress)>info.RegionSize-length ||
    std::memcmp(result,entry->bytes.data(),length)!=0){
  logger("VAO83 skip req=%u length=%u caller=%08X tag=%u protection=%X",di2VaoRequest,length,unsigned(rva),unsigned(tag),unsigned(info.Protect));
  return;
 }
 constexpr char before[]="@Presentation/VirtualReaderData.lua";
 constexpr char after[] ="@Presentation/VirtualReaderD83a.lua";
 static_assert(sizeof(before)==sizeof(after));
 // Only the source label in this known Lua 5.1 chunk changes.
 constexpr size_t offset=16;
 if(std::memcmp(entry->bytes.data()+offset,before,sizeof(before))!=0)return;
 auto payload=entry->bytes;
 std::memcpy(payload.data()+offset,after,sizeof(after));
 if(!armed83.exchange(false))return;
 std::memcpy(result,payload.data(),length);
 logger("VAO83 label req=%u buffer=%p bytes=%u post_equal=%d",di2VaoRequest,result,length,int(std::memcmp(result,payload.data(),length)==0));
}
std::atomic<unsigned> vaoTraces{0}, requestIds{0};
// Copy native input under SEH; keep C++ objects outside this function.
bool snapshot(const char* path, char* out, std::uint32_t* size, unsigned& length) noexcept {
 __try { if(!path)return false; for(unsigned i=0;i<1024;++i){out[i]=path[i];if(!out[i]){length=size?*size:0;return true;}} }
 __except(EXCEPTION_EXECUTE_HANDLER){} return false;
}

struct Plan84 {
 const char *path,*archive,*member,*archiveHash,*modHash,*stockHash;
 unsigned stock,modified;
 const crabe::vao::Entry* entry=nullptr;
};
Plan84 plans84[]={
#include "catalyst84.inc"
};
// Only DNAX paths with observed native allocation and release lifetimes.
bool observedDnax(const char* path){
 return !_stricmp(path,"characters/avg_wintersoldier.dnax") ||
        !_stricmp(path,"characters/trn_clu.dnax") ||
        !_stricmp(path,"characters/tb_cars_mcqueen_infinite.dnax");
}
// Character scripts use native allocation tag zero, unlike startup database Lua.
bool observedCharacterLua(const char* path){
 return !_stricmp(path,"gamedb/core/in2_avg_wintersoldier.lua") ||
        !_stricmp(path,"gamedb/core/in2_avg_wintersoldier_toolset.lua") ||
        !_stricmp(path,"gamedb/core/in2_trn_clu.lua");
}
void prepare84(const std::filesystem::path& game,bool zone,bool toybox,bool dnax,bool characterLua){
 std::map<std::string,std::string> hashes;
 for(auto& p:plans84){
  auto& hash=hashes[p.archive];
  if(hash.empty()){
   std::ifstream f(game/p.archive,std::ios::binary|std::ios::ate);
   if(f && f.tellg()>0 && f.tellg()<128*1024*1024){
    std::vector<unsigned char> data(size_t(f.tellg()));
    f.seekg(0);
    if(f.read(reinterpret_cast<char*>(data.data()),data.size()))hash=crabe::vao::sha256(data);
   }
  }
  auto e=vaoRegistry.resolve(p.archive,p.member);
  bool valid=hash==p.archiveHash && e && e->hash==p.modHash && e->bytes.size()==p.modified;
  const bool tb=std::string(p.path)=="gamedb/core/toybox_actors.lua" || std::string(p.path)=="gamedb/core/toyboxdatamap.lua";
  bool eligible=valid && p.stock && (std::string(p.path)=="presentation/virtualreaderdata.lua" || (zone && std::string(p.path)=="gamedb/core/zonelist.lua") || (toybox && tb) || (dnax && observedDnax(p.path)) || (characterLua && observedCharacterLua(p.path)));
  if(eligible)p.entry=e;
  logger("VAO84 plan path=%s valid=%d stock=%u payload=%u mode=%s",p.path,int(valid),p.stock,p.modified,!valid?"fallback":!p.stock?"missing":eligible?"enabled":"observe");
 }
}
struct Scope84 {
 unsigned id=0;
 Plan84* plan=nullptr;
 unsigned tag=0, capacity=0;
 Scope84(const char* path,void* caller,std::uint32_t* size,std::uintptr_t a,std::uintptr_t b,std::uintptr_t c,std::uintptr_t d){
  if(!path||!size||a||b||!di2VaoRequest)return;
  auto rva=reinterpret_cast<std::uintptr_t>(caller)-reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
  char buf[1024]{};
  unsigned unused=0;
  if(!snapshot(path,buf,nullptr,unused))return;
  for(char& ch:buf)if(ch=='\\')ch='/';
  for(auto& p:plans84)if(p.entry&&!_stricmp(buf,p.path)){
   const bool reader=!_stricmp(buf,"presentation/virtualreaderdata.lua") && rva==0xe3d39b && c==128 && d==0;
   const bool zone=(!_stricmp(buf,"gamedb/core/zonelist.lua") || !_stricmp(buf,"gamedb/core/toybox_actors.lua") || !_stricmp(buf,"gamedb/core/toyboxdatamap.lua")) && rva==0x341740 && c==0 && d==1;
   const bool dnax=observedDnax(buf) && rva==0x3888cc && c==127 && d==1;
   const bool characterLua=observedCharacterLua(buf) && rva==0x341740 && c==0 && d==1;
   if(!reader&&!zone&&!dnax&&!characterLua)break;
   const unsigned nativeTag=characterLua?0:(reader?128:127);
   if(requests85.begin(di2VaoRequest,p.stock,p.modified,nativeTag)){
    id=di2VaoRequest;
    plan=&p;
    tag=nativeTag;
    capacity=(std::max)(p.stock,p.modified+1);
   }
   break;
  }
 }
 ~Scope84(){if(id)requests85.end(id);}
 void finish(void* result,std::uint32_t* size) noexcept{
  if(!plan)return;
  auto& p=*plan;
  try{
   auto data=static_cast<unsigned char*>(result);
   if(result && requests85.matches(id,result,capacity) && *size==p.stock &&
      verified84(result,id,capacity,tag) &&
      crabe::vao::sha256(std::vector<unsigned char>(data,data+p.stock))==p.stockHash){
    std::memcpy(data,p.entry->bytes.data(),p.modified);
    data[p.modified]=0;
    *size=p.modified;
    logger("VAO85 applied req=%u buffer=%p old=%u new=%u equal=%d path=%s",id,result,p.stock,p.modified,int(!std::memcmp(data,p.entry->bytes.data(),p.modified)),p.path);
    return;
   }
  }catch(...){}
  logger("VAO85 fallback req=%u buffer=%p",id,result);
 }
};
void traceVao(const char* path,std::uint32_t* size,void* result,std::uintptr_t a,std::uintptr_t b,std::uintptr_t c,std::uintptr_t d,void* caller){
 char name[1024]{}; unsigned length=0;
 if(!snapshot(path,name,size,length)||!logger)return;
 try {
  std::string key=name; for(auto& ch:key){if(ch=='\\')ch='/';if(ch>='A'&&ch<='Z')ch+=32;}
  auto ext=key.find_last_of('.'); auto suffix=ext==key.npos?std::string{}:key.substr(ext);
  if(suffix!=".lua"&&suffix!=".dnax"&&suffix!=".dct"&&suffix!=".zip")return;
  if(key.find("textures/")!=key.npos)return;
  if(vaoTraces.fetch_add(1)>=20000)return;
  const auto split=key.find(".zip/");
  const auto* hit=split==key.npos?nullptr:vaoRegistry.resolve(key.substr(0,split+4),key.substr(split+5));
  if(key=="presentation/virtualreaderdata.lua"){
   hit=vaoRegistry.resolve(archive82,member82);
   if(hit)test83(result,length,caller,c);
  }
  logger("VAO TRACE tid=%lu req=%u path='%s' caller=%p args=%08X,%08X,%08X,%08X result=%p size=%u qualified_match=%s",GetCurrentThreadId(),di2VaoRequest,name,caller,unsigned(a),unsigned(b),unsigned(c),unsigned(d),result,length,hit?hit->mod.c_str():"none");
 }catch(...){}
}
#endif
std::atomic<unsigned> traces{0};
void trace(const char* path,std::uint32_t* size,void* result){
 __try{if(path&&logger&&traces.fetch_add(1)<250)logger("EngineAssetProbe: '%s' result=%p bytes=%u",path,result,size?*size:0);}__except(EXCEPTION_EXECUTE_HANDLER){}
}
void* __cdecl hooked(const char* path,std::uint32_t* size,std::uintptr_t a,std::uintptr_t b,std::uintptr_t c,std::uintptr_t d){
 #ifdef CRABELOADER_ENABLE_DI2
 struct RequestScope { unsigned previous; RequestScope():previous(di2VaoRequest){if(vaoProbe)di2VaoRequest=++requestIds;} ~RequestScope(){di2VaoRequest=previous;} } scope;
 #endif
#ifdef CRABELOADER_ENABLE_DI2
 Scope84 trial(path,_ReturnAddress(),size,a,b,c,d);
#endif
 void* result=dispatchDi2Asset(path,size,a,b,c,d,original,allocator,readDi2AssetOverride,logger);
 if(probe)trace(path,size,result);
#ifdef CRABELOADER_ENABLE_DI2
 if(vaoProbe)traceVao(path,size,result,a,b,c,d,_ReturnAddress());
 trial.finish(result,size);
#endif
 return result;
}
}
unsigned long di2AssetServed();unsigned long di2AssetFailed();
bool installDi2EngineAssets(const std::filesystem::path& game,Di2ModLog log){
 if(active)return true;logger=log;
 if(std::filesystem::exists(game/"crabe_disable_asset_override.txt")){log("EngineAssetLoader: disabled by marker");return false;}
 auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
 auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
 if(nt->FileHeader.TimeDateStamp!=0x58544921 || nt->OptionalHeader.SizeOfImage!=0x184d000 || !matchDi2AssetCode(base+di2_asset_profile::loadRva,base+di2_asset_profile::allocRva)){
  log("EngineAssetLoader: DI2 executable or full function fingerprints differ; hook refused");return false;
 }
 MH_STATUS status;if(!initializeHookRuntime(status))return false;
 #ifdef CRABELOADER_ENABLE_DI2
 vaoProbe=std::filesystem::exists(game/"crabe_probe_vao.txt");
 installDi2VaoContext(game,log);
 if(vaoProbe && std::filesystem::exists(game/"crabe_probe_vao_context.txt") &&
    std::filesystem::exists(game/"crabe_probe_vao_ownership.txt") &&
    (std::filesystem::exists(game/"crabe_test_vao84.txt") || std::filesystem::exists(game/"crabe_test_vao85.txt") || std::filesystem::exists(game/"crabe_test_vao86a.txt") || std::filesystem::exists(game/"crabe_test_vao86b.txt") || std::filesystem::exists(game/"crabe_test_vao86c.txt"))){
  try{const bool characterLua=std::filesystem::exists(game/"crabe_test_vao86c.txt");const bool dnax=characterLua || std::filesystem::exists(game/"crabe_test_vao86b.txt");const bool tb=dnax || std::filesystem::exists(game/"crabe_test_vao86a.txt");prepare84(game,tb || std::filesystem::exists(game/"crabe_test_vao85.txt"),tb,dnax,characterLua);}catch(...){for(auto& p:plans84)p.entry=nullptr;log("VAO84 preflight failed");}
 }else if(vaoProbe && std::filesystem::exists(game/"crabe_probe_vao_context.txt") &&
    std::filesystem::exists(game/"crabe_probe_vao_ownership.txt") &&
    std::filesystem::exists(game/"crabe_test_vao83.txt")){
  try{
   stock82.load(game/"vao82_stock","stock82",0);
   armed83.store(true);
   log("VAO83 source label test armed");
  }catch(...){log("VAO83 rejected stock fixture");}
 }
#endif
 auto target=base+di2_asset_profile::loadRva;
 allocator=reinterpret_cast<Di2AssetAlloc>(base+di2_asset_profile::allocRva);
 if(MH_CreateHook(target,reinterpret_cast<void*>(hooked),reinterpret_cast<void**>(&original))!=MH_OK){log("EngineAssetLoader: hook creation failed");return false;}
 if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);log("EngineAssetLoader: hook enabling failed");return false;}
 probe=std::filesystem::exists(game/"crabe_probe_asset_loader.txt");active=true;
 log("EngineAssetLoader: DI2 hook active; load RVA=%08X alloc RVA=%08X; loose MTB requires allowLooseMaterials=true",di2_asset_profile::loadRva,di2_asset_profile::allocRva);return true;
}
void drawDi2EngineAssetStats(){
 ImGui::Text("Engine asset hook: %s; loose assets served: %lu; failures: %lu",active?"active":"inactive",di2AssetServed(),di2AssetFailed());
}

#ifdef CRABELOADER_ENABLE_DI2
void prepareDi2Vao(const std::vector<Di2Mod>& mods,Di2ModLog log){
 int priority=0;
 for(const auto& mod:mods){++priority;try{if(std::filesystem::exists(mod.root/"vao.json")){vaoRegistry.load(mod.root,mod.id,priority);log("VAO registered %s",mod.id.c_str());}}catch(const std::exception& e){log("VAO rejected %s: %s",mod.id.c_str(),e.what());}}
 log("VAO shadow registry: %u members, %u conflicts; replacement disabled",unsigned(vaoRegistry.size()),unsigned(vaoRegistry.conflicts()));
}
#endif
