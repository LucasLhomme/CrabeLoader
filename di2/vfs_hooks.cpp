#include "vfs.hpp"
#include <windows.h>
#include <MinHook.h>
#include <imgui.h>
#include <memory>
#include <fstream>
#include "engine_assets.hpp"
#include "vao_context.hpp"
namespace {
Di2VfsIndex index;
Di2ModLog logger=nullptr;
std::atomic<bool> enabled{false};
std::atomic<unsigned long> hits{0};
thread_local bool busy=false;
std::atomic<Di2FileObserver> fileObserver{nullptr};
bool traceZipOpens=false;
std::atomic<unsigned> zipEvents{0};
void traceZip(const std::filesystem::path& path,HANDLE handle,DWORD error){
 if(!traceZipOpens || !logger || _wcsicmp(path.extension().c_str(),L".zip")!=0)return;
 auto name=path.generic_string();
 for(auto& c:name)if(c>='A' && c<='Z')c+=32;
 auto start=name.rfind("/assets/");
 if(start!=std::string::npos)name.erase(0,start+1);
 if(name.find("assets/")!=0 || name.find("assets/textures/")==0 || zipEvents.fetch_add(1)>=8192)return;
 const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
 auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
 auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
 const auto limit=base+nt->OptionalHeader.SizeOfImage;
 void* frames[32]{};
 const auto count=CaptureStackBackTrace(1,32,frames,nullptr);
 std::string stack;
 for(USHORT i=0;i<count;++i){
  auto pc=reinterpret_cast<uintptr_t>(frames[i]);
  if(pc>=base && pc<limit){
   char buf[16];sprintf_s(buf,"%08X",unsigned(pc-base));
   if(!stack.empty())stack+=',';
   stack+=buf;
  }
 }
 logger("VAO ZIP path='%s' tid=%lu req=%u handle=%p ok=%u error=%lu return_rvas=%s",name.c_str(),GetCurrentThreadId(),di2VaoRequest,handle,
        unsigned(handle!=INVALID_HANDLE_VALUE),handle==INVALID_HANDLE_VALUE?error:0UL,stack.empty()?"none":stack.c_str());
}
HANDLE observed(HANDLE handle,const std::filesystem::path& path){
 auto error=GetLastError();if(traceZipOpens){try{traceZip(path,handle,error);}catch(...){}}if(handle!=INVALID_HANDLE_VALUE)if(auto callback=fileObserver.load()){try{callback(path);}catch(...){}}
 SetLastError(error);return handle;
}
struct Guard {Guard(){busy=true;}~Guard(){busy=false;}};
using CFA=decltype(&CreateFileA);using CFW=decltype(&CreateFileW);
using AFA=decltype(&GetFileAttributesA);using AFW=decltype(&GetFileAttributesW);
using AEA=decltype(&GetFileAttributesExA);using AEW=decltype(&GetFileAttributesExW);
CFA createA=nullptr;CFW createW=nullptr;AFA attrA=nullptr;AFW attrW=nullptr;AEA exA=nullptr;AEW exW=nullptr;
bool readOnly(DWORD access,DWORD disposition){
 constexpr DWORD writes=GENERIC_WRITE|GENERIC_ALL|DELETE|WRITE_DAC|WRITE_OWNER|FILE_WRITE_DATA|FILE_APPEND_DATA|FILE_WRITE_EA|FILE_WRITE_ATTRIBUTES;
 return disposition==OPEN_EXISTING && !(access&writes);
}
const Di2VfsProvider* lookup(const std::filesystem::path& path){
 auto provider=index.resolve(path);if(provider){auto n=hits.fetch_add(1);if(n<200 && logger)logger("VFS served %s from %s",path.string().c_str(),provider->mod.c_str());}return provider;
}
HANDLE WINAPI hookCreateA(LPCSTR path,DWORD access,DWORD share,LPSECURITY_ATTRIBUTES security,DWORD disposition,DWORD flags,HANDLE templ){
 if(!enabled || busy || !path || !readOnly(access,disposition) || (flags&FILE_FLAG_DELETE_ON_CLOSE))return createA(path,access,share,security,disposition,flags,templ);
 Guard guard;try{if(auto p=lookup(std::filesystem::path(path)))return observed(createW(p->file.c_str(),access,share,security,disposition,flags,templ),p->file);}catch(...){}
 auto handle=createA(path,access,share,security,disposition,flags,templ);auto error=GetLastError();try{observed(handle,std::filesystem::path(path));}catch(...){}SetLastError(error);return handle;
}
HANDLE WINAPI hookCreateW(LPCWSTR path,DWORD access,DWORD share,LPSECURITY_ATTRIBUTES security,DWORD disposition,DWORD flags,HANDLE templ){
 if(!enabled || busy || !path || !readOnly(access,disposition) || (flags&FILE_FLAG_DELETE_ON_CLOSE))return createW(path,access,share,security,disposition,flags,templ);
 Guard guard;try{if(auto p=lookup(std::filesystem::path(path)))return observed(createW(p->file.c_str(),access,share,security,disposition,flags,templ),p->file);}catch(...){}
 auto handle=createW(path,access,share,security,disposition,flags,templ);auto error=GetLastError();try{observed(handle,std::filesystem::path(path));}catch(...){}SetLastError(error);return handle;
}
DWORD WINAPI hookAttrA(LPCSTR path){
 if(!enabled || busy || !path)return attrA(path);Guard guard;
 try{if(auto p=lookup(std::filesystem::path(path)))return attrW(p->file.c_str());}catch(...){}return attrA(path);
}
DWORD WINAPI hookAttrW(LPCWSTR path){
 if(!enabled || busy || !path)return attrW(path);Guard guard;
 try{if(auto p=lookup(std::filesystem::path(path)))return attrW(p->file.c_str());}catch(...){}return attrW(path);
}
BOOL WINAPI hookExA(LPCSTR path,GET_FILEEX_INFO_LEVELS level,LPVOID out){
 if(!enabled || busy || !path)return exA(path,level,out);Guard guard;
 try{if(auto p=lookup(std::filesystem::path(path)))return exW(p->file.c_str(),level,out);}catch(...){}return exA(path,level,out);
}
BOOL WINAPI hookExW(LPCWSTR path,GET_FILEEX_INFO_LEVELS level,LPVOID out){
 if(!enabled || busy || !path)return exW(path,level,out);Guard guard;
 try{if(auto p=lookup(std::filesystem::path(path)))return exW(p->file.c_str(),level,out);}catch(...){}return exW(path,level,out);
}
}
void setDi2FileObserver(Di2FileObserver observer){fileObserver=observer;}
bool installDi2Vfs(const std::filesystem::path& game,const std::vector<Di2Mod>& mods,Di2ModLog log){
 if(enabled)return true;logger=log;traceZipOpens=std::filesystem::exists(game/"crabe_probe_vao.txt");index.build(game,mods,log);
 auto status=MH_Initialize();if(status!=MH_OK && status!=MH_ERROR_ALREADY_INITIALIZED){log("VFS MinHook initialization failed: %d",status);return false;}
 struct Hook {const char* name;void* detour;void** original;void* target;};
 Hook hooks[]={
  {"CreateFileA",reinterpret_cast<void*>(hookCreateA),reinterpret_cast<void**>(&createA)},
  {"CreateFileW",reinterpret_cast<void*>(hookCreateW),reinterpret_cast<void**>(&createW)},
  {"GetFileAttributesA",reinterpret_cast<void*>(hookAttrA),reinterpret_cast<void**>(&attrA)},
  {"GetFileAttributesW",reinterpret_cast<void*>(hookAttrW),reinterpret_cast<void**>(&attrW)},
  {"GetFileAttributesExA",reinterpret_cast<void*>(hookExA),reinterpret_cast<void**>(&exA)},
  {"GetFileAttributesExW",reinterpret_cast<void*>(hookExW),reinterpret_cast<void**>(&exW)}};
 auto kernel=GetModuleHandleW(L"kernel32.dll");
 for(auto& h:hooks){
  h.target=reinterpret_cast<void*>(GetProcAddress(kernel,h.name));
  if(!h.target || MH_CreateHook(h.target,h.detour,h.original)!=MH_OK){
   log("VFS hook creation failed: %s; all VFS hooks rolled back",h.name);
   for(auto& existing:hooks)if(*existing.original)MH_RemoveHook(existing.target);
   return false;
  }
 }
 for(auto& h:hooks)if(MH_EnableHook(h.target)!=MH_OK){
  for(auto& existing:hooks){MH_DisableHook(existing.target);MH_RemoveHook(existing.target);}
  log("VFS hook enabling failed; all VFS hooks rolled back");return false;
 }
 enabled=true;log("VFS Windows file hooks active; engine archive-member overrides not yet implemented");return true;
}
void drawDi2Vfs(){
 drawDi2EngineAssetStats();
 ImGui::Text("Windows asset overrides: %s",enabled?"active":"inactive");
 ImGui::Text("Indexed paths: %u; redirected requests: %lu",unsigned(index.entries().size()),hits.load());
 ImGui::TextWrapped("mods/<mod>/assets mirrors the game assets folder. Later resolved mod wins. Read opens and attributes are redirected; writes pass through. The engine hook serves loose MTB/TBODY assets. Materials require allowLooseMaterials=true. Restart after changing assets.");
 ImGui::BeginChild("VFS entries",ImVec2(0,0),true);
 for(const auto& [path,providers]:index.entries()){
  ImGui::TextWrapped("%s -> %s%s",path.c_str(),providers.back().mod.c_str(),providers.size()>1?" [CONFLICT]":"");
  if(providers.size()>1)for(const auto& p:providers)ImGui::TextWrapped("  %s: %s",p.mod.c_str(),p.file.string().c_str());
 }
 ImGui::EndChild();
}
std::optional<std::vector<unsigned char>> readDi2AssetOverride(const char* path,bool material){
 if(!path)return {};
 const auto* entry=index.resolveAsset(std::filesystem::path(path));if(!entry)return {};
 if((material||entry->file.extension()==L".mtb")&&!entry->allowLooseMaterials)return {};
 std::ifstream file(entry->file,std::ios::binary|std::ios::ate);if(!file)return {};
 const auto length=file.tellg();if(length<=0||length>128u*1024u*1024u)return {};
 std::vector<unsigned char> bytes(static_cast<size_t>(length));file.seekg(0);
 if(!file.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size())))return {};
 if(file.peek()!=std::char_traits<char>::eof())return {};
 return bytes;
}
