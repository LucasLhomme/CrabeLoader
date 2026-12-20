#include "audio_profiles.hpp"
#include <windows.h>
#include <MinHook.h>
#include <imgui.h>
#include <atomic>
#include <cstring>
#include <cctype>
#include <map>
#include <set>
namespace {
struct Descriptor {unsigned type;const char* file;const char* directory;const char* group;const char* full;};
static_assert(sizeof(Descriptor)==20);
using Admission=bool(__thiscall*)(void*,const Descriptor*,bool,signed char*);
Admission original{};std::map<std::string,std::string> aliases;Di2ModLog logger{};bool ready=false;
std::atomic<unsigned> hits{},rejected{};std::string status="No audio admission aliases requested.";
// Bounded reads of trusted image metadata, with SEH kept outside C++ unwinding.
bool imageString(const char* p,char* out,unsigned size){__try{for(unsigned i=0;i<size;++i){out[i]=p[i];if(!out[i])return true;}return false;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
bool tables(unsigned char* base,std::set<std::string>& fev,std::set<std::string>& fsb){
 for(auto spec:{std::pair{0x19478d8u,24u},std::pair{0x194a560u,16u}}){
  bool ended=false;for(unsigned i=0;i<2048;++i){auto p=*reinterpret_cast<const char**>(base+spec.first-0x400000+i*spec.second);if(!p){ended=true;break;}
   char name[128]{};if(!imageString(p,name,sizeof(name)))return false;for(char* c=name;*c;++c)*c=char(std::tolower(static_cast<unsigned char>(*c)));
   (spec.second==24?fev:fsb).insert(name);
  }if(!ended)return false;
 }return true;
}
bool __fastcall admission(void* self,void*,const Descriptor* descriptor,bool event,signed char* priority){
 char name[128]{};if(!descriptor||!descriptor->file||!imageString(descriptor->file,name,sizeof(name)))return original(self,descriptor,event,priority);
 for(char* p=name;*p;++p)*p=char(std::tolower(static_cast<unsigned char>(*p)));
 auto found=aliases.find(name);if(found==aliases.end())return original(self,descriptor,event,priority);
 auto copy=*descriptor;copy.file=found->second.c_str();
 bool allowed=original(self,&copy,event,priority);auto n=hits.fetch_add(1);if(!allowed)++rejected;
 if(n<64&&logger)logger("AUDIO PROFILE %s uses %s: admitted=%d (actual load path unchanged)",name,copy.file,allowed);
 return allowed;
}
}
bool installDi2AudioProfiles(const std::vector<Di2Mod>& mods,Di2ModLog log){
 logger=log;if(ready)return true;std::vector<Di2AudioAlias> requested;for(auto& m:mods)requested.insert(requested.end(),m.audioAliases.begin(),m.audioAliases.end());if(requested.empty())return true;
 auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);auto pe=reinterpret_cast<IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
 auto fail=[&](const char* message){aliases.clear();status=message;if(log)log("AUDIO PROFILE refused: %s",message);return false;};
 if(pe->FileHeader.TimeDateStamp!=0x58544921||pe->OptionalHeader.SizeOfImage!=0x184d000)return fail("Unsupported DI2 executable.");
 const unsigned char fingerprint[]={0x83,0xec,0x4c,0x53,0x55,0x8b,0x6c,0x24,0x58,0x8b,0x45,0x04,0x56,0x57};auto site=base+0x13f4440-0x400000;
 if(std::memcmp(site,fingerprint,sizeof(fingerprint)))return fail("Native audio-admission fingerprint mismatch.");
 std::set<std::string> fev,fsb;if(!tables(base,fev,fsb))return fail("Native audio-profile table validation failed.");
 for(auto& a:requested){auto& native=std::filesystem::path(a.name).extension()==".fev"?fev:fsb;
  if(native.contains(a.name))return fail("An alias would replace a native registered name.");
  if(!native.contains(a.profile))return fail("Donor profile is not present in the native table.");
  auto found=aliases.find(a.name);if(found!=aliases.end()&&found->second!=a.profile)return fail("Conflicting mod audio aliases.");
  aliases[a.name]=a.profile;
 }
 auto result=MH_Initialize();if(result!=MH_OK&&result!=MH_ERROR_ALREADY_INITIALIZED)return fail("MinHook initialization failed.");
 if(MH_CreateHook(site,reinterpret_cast<void*>(admission),reinterpret_cast<void**>(&original))!=MH_OK)return fail("Cannot create audio-admission hook.");
 if(MH_EnableHook(site)!=MH_OK){MH_RemoveHook(site);return fail("Cannot enable audio-admission hook.");}
 ready=true;status="Opt-in native audio profiles active: "+std::to_string(aliases.size())+" aliases.";if(log)log("AUDIO PROFILE %s",status.c_str());return true;
}
void drawDi2AudioProfiles(){ImGui::TextWrapped("%s",status.c_str());if(ready){ImGui::Text("Admission calls: %u; refused by native budget check: %u",hits.load(),rejected.load());if(ImGui::TreeNode("Mod audio profile aliases")){for(auto& [name,profile]:aliases)ImGui::BulletText("%s -> %s",name.c_str(),profile.c_str());ImGui::TreePop();}}}
