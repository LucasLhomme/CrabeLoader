#include "engine_assets.hpp"
#include "engine_asset_profile.hpp"
#include <windows.h>
#include <cstring>
#include <atomic>
namespace {
std::atomic<unsigned long> served{0},failed{0};
thread_local bool inside=false;
bool copyPath(const char* input,char(&out)[260]) noexcept {
 if(!input)return false;
 __try{for(unsigned i=0;i<260;i++){out[i]=input[i];if(!out[i])return true;}}__except(EXCEPTION_EXECUTE_HANDLER){}
 return false;
}
void* allocate(const std::vector<unsigned char>& bytes,std::uint32_t* size,Di2AssetAlloc alloc) noexcept {
 // A native allocation keeps ownership compatible with the game's release path.
 __try{
  if(size){auto before=*size;*size=before;}
  void* result=alloc(static_cast<std::uint32_t>(bytes.size()+1));if(!result)return nullptr;
  std::memcpy(result,bytes.data(),bytes.size());static_cast<unsigned char*>(result)[bytes.size()]=0;
  if(size)*size=static_cast<std::uint32_t>(bytes.size());return result;
 }__except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}
}
}
bool matchDi2AssetCode(const unsigned char* load,const unsigned char* alloc){
 if(!load||!alloc)return false;
 __try{
  for(unsigned i=0;i<sizeof(di2_asset_profile::loadBytes);i++)if((i<9||i>=13)&&load[i]!=di2_asset_profile::loadBytes[i])return false;
  return std::memcmp(alloc,di2_asset_profile::allocBytes,sizeof(di2_asset_profile::allocBytes))==0;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void* dispatchDi2Asset(const char* path,std::uint32_t* size,std::uintptr_t a,std::uintptr_t b,std::uintptr_t c,std::uintptr_t d,Di2AssetLoad original,Di2AssetAlloc alloc,Di2AssetRead read,Di2ModLog log){
 if(inside)return original(path,size,a,b,c,d);
 char name[260]{};
 if(alloc&&read&&copyPath(path,name)){
  auto n=std::strlen(name);bool material=n>4&&_stricmp(name+n-4,".mtb")==0;
  bool texture=n>6&&_stricmp(name+n-6,".tbody")==0;
  if(material||texture){
   struct Guard{Guard(){inside=true;}~Guard(){inside=false;}} guard;
   try{
    auto bytes=read(name,material);
    if(bytes && !bytes->empty() && bytes->size()<=128u*1024u*1024u){
     if(void* result=allocate(*bytes,size,alloc)){
      auto count=served.fetch_add(1);if(count<500&&log)log("EngineAssetLoader: served loose override '%s' (%u bytes)",name,unsigned(bytes->size()));return result;
     }
     failed++;if(log)log("EngineAssetLoader: allocation failed for '%s'; falling back",name);
    }
   }catch(...){failed++;if(log)log("EngineAssetLoader: read failed for '%s'; falling back",name);}
  }
 }
 return original(path,size,a,b,c,d);
}
unsigned long di2AssetServed(){return served.load();}
unsigned long di2AssetFailed(){return failed.load();}
