#include "audio_browser.hpp"
#include "fsb_sample_names.hpp"
#include <windows.h>
#include <algorithm>
#include <cstdio>
namespace di2audio {
namespace {
// FMOD Ex 4.x C ABI, Win32 stdcall. Structures verified by native harness.
struct WaveBankInfo {char name[256];int streamrefcnt,samplerefcnt,numstreams,maxstreams,streamsinuse;unsigned streammemory,samplememory;int type;};
struct SystemInfo {int numevents{},numinstances{},maxwavebanks{};WaveBankInfo* wavebankinfo{};int numplayingevents{};void** playingevents{};int numloadsqueued[5]{};};
struct ProjectInfo {int index{};char name[256]{};int numevents{},numinstances{},maxwavebanks{};WaveBankInfo* wavebankinfo{};int numplayingevents{};void** playingevents{};};
static_assert(sizeof(WaveBankInfo)==288 && sizeof(SystemInfo)==44 && sizeof(ProjectInfo)==284);
using SystemGetInfo=int(WINAPI*)(void*,SystemInfo*);
using GetSystem=int(WINAPI*)(void*,void**);
using GetCount=int(WINAPI*)(void*,int*);
using ByIndex=int(WINAPI*)(void*,int,void**);
using ProjectGetInfo=int(WINAPI*)(void*,ProjectInfo*);
using CreateSound=int(WINAPI*)(void*,const char*,unsigned,void*,void**);
using GetName=int(WINAPI*)(void*,char*,int);
using GetLength=int(WINAPI*)(void*,unsigned*,unsigned);
using PlaySound=int(WINAPI*)(void*,int,void*,int,void**);
using SetVolume=int(WINAPI*)(void*,float);
using SetPaused=int(WINAPI*)(void*,int);
using SetMode=int(WINAPI*)(void*,unsigned);
using One=int(WINAPI*)(void*);
SystemGetInfo sysInfo{};GetSystem getSystem{};GetCount numProjects{},numSubs{};ByIndex projectByIndex{},subByIndex{};
ProjectGetInfo projectInfo{};CreateSound createSound{};GetName getName{};GetLength getLength{};PlaySound playSound{};
SetVolume setVolume{};SetPaused setPaused{};SetMode setMode{};One stopChannel{},releaseSound{};
template<class T>bool resolve(HMODULE m,const char* name,T& value){value=reinterpret_cast<T>(GetProcAddress(m,name));return value!=nullptr;}
std::string error(const char* operation,int code){return std::string(operation)+" returned FMOD result "+std::to_string(code);}
}
bool Backend::bind(){
 auto ev=GetModuleHandleW(L"fmod_event.dll"),fm=GetModuleHandleW(L"fmodex.dll");
 if(!ev||!fm){data.status="FMOD modules are not loaded yet.";return false;}
 bool ok=true;
#define API(module,name,var) ok=resolve(module,name,var)&&ok
 API(ev,"FMOD_EventSystem_GetInfo",sysInfo);API(ev,"FMOD_EventSystem_GetSystemObject",getSystem);
 API(ev,"FMOD_EventSystem_GetNumProjects",numProjects);API(ev,"FMOD_EventSystem_GetProjectByIndex",projectByIndex);API(ev,"FMOD_EventProject_GetInfo",projectInfo);
 API(fm,"FMOD_System_CreateSound",createSound);API(fm,"FMOD_Sound_GetNumSubSounds",numSubs);API(fm,"FMOD_Sound_GetSubSound",subByIndex);
 API(fm,"FMOD_Sound_GetName",getName);API(fm,"FMOD_Sound_GetLength",getLength);API(fm,"FMOD_System_PlaySound",playSound);
 API(fm,"FMOD_Channel_SetVolume",setVolume);API(fm,"FMOD_Channel_SetPaused",setPaused);API(fm,"FMOD_Sound_SetMode",setMode);
 API(fm,"FMOD_Channel_Stop",stopChannel);API(fm,"FMOD_Sound_Release",releaseSound);
#undef API
 if(!ok)data.status="Required FMOD Ex export is unavailable; audio actions disabled.";
 return ok;
}
bool Backend::refresh(void* eventSystem){
 if(!bind()||!eventSystem)return false;
 close();data.banks.clear();data.projects.clear();
 int result=getSystem(eventSystem,&system);if(result||!system){data.status=error("GetSystemObject",result);return false;}
 SystemInfo info{};result=sysInfo(eventSystem,&info);if(result){data.status=error("EventSystem_GetInfo count",result);return false;}
 std::vector<WaveBankInfo> banks(std::clamp(info.maxwavebanks,0,2048));info={};info.maxwavebanks=int(banks.size());info.wavebankinfo=banks.empty()?nullptr:banks.data();
 result=sysInfo(eventSystem,&info);if(result){data.status=error("EventSystem_GetInfo banks",result);return false;}
 for(int i=0;i<std::clamp(info.maxwavebanks,0,int(banks.size()));++i){auto& b=banks[i];b.name[255]=0;data.banks.push_back({b.name,b.streamrefcnt,b.samplerefcnt,b.numstreams,b.streammemory,b.samplememory});}
 int count=0;result=numProjects(eventSystem,&count);if(result){data.status=error("GetNumProjects",result);return false;}
 for(int i=0;i<std::clamp(count,0,1024);++i){void* project=nullptr;ProjectInfo p{};if(!projectByIndex(eventSystem,i,&project)&&project&&!projectInfo(project,&p)){p.name[255]=0;data.projects.push_back({p.name,p.numevents});}}
 data.status="Snapshot refreshed: "+std::to_string(data.projects.size())+" projects, "+std::to_string(data.banks.size())+" bank references.";
 if(info.maxwavebanks>int(banks.size()))data.status+=" Bank list truncated at 2048.";
 return true;
}
bool Backend::openBank(void* eventSystem,const std::filesystem::path& path){
 if(!bind()||!eventSystem)return false;
 close();int result=getSystem(eventSystem,&system);if(result||!system){data.status=error("GetSystemObject",result);return false;}
 // Preview owns a separate streaming handle. Never release game-owned banks.
 result=createSound(system,path.string().c_str(),0x80|0x8|0x1,nullptr,&bank);
 if(result||!bank){data.status=error("Preview bank open",result);return false;}
 int count=0;result=numSubs(bank,&count);if(result||count<0||count>32768){close();data.status="Invalid preview subsound count.";return false;}
 auto diskNames=readDi2FsbNames(path);
 for(int i=0;i<(count?count:1);++i){void* sound=bank;if(count&&subByIndex(bank,i,&sound))continue;char name[512]{};unsigned length=0;
  getName(sound,name,sizeof(name));
  if(diskNames.size()==size_t(count))std::snprintf(name,sizeof(name),"%s",diskNames[i].c_str());
  if(!name[0])std::snprintf(name,sizeof(name),"%s / sample %d",path.filename().string().c_str(),i+1);
  getLength(sound,&length,1);data.samples.push_back({count?i:-1,name,length});}
 data.previewFile=path.string();data.status="Preview opened from disk; "+std::to_string(data.samples.size())+" samples. Game banks unchanged.";return true;
}
bool Backend::play(void* eventSystem,int index,float volume){
 if(!eventSystem||!bank||!system){data.status="Open a bank first.";return false;}
 if(std::none_of(data.samples.begin(),data.samples.end(),[&](auto& s){return s.index==index;})){data.status="Sample selection is stale.";return false;}
 stop();void* sound=bank;int result=0;if(index>=0)result=subByIndex(bank,index,&sound);
 if(result){data.status=error("GetSubSound",result);return false;}
 result=setMode(sound,0x8|0x1);if(!result)result=playSound(system,-1,sound,1,&channel);
 if(!result)result=setVolume(channel,std::clamp(volume,0.0f,1.0f));if(!result)result=setPaused(channel,0);
 if(result){stop();data.status=error("Sample play",result);return false;}
 data.status="Playing selected sample (2D, no dialogue cooldown/subtitles).";return true;
}
void Backend::stop(){if(channel&&stopChannel)stopChannel(channel);channel=nullptr;}
void Backend::close(){stop();if(bank&&releaseSound)releaseSound(bank);bank=nullptr;data.samples.clear();data.previewFile.clear();}
void Backend::abandon(){bank=nullptr;system=nullptr;channel=nullptr;data=Snapshot{};data.status="Audio system changed; refresh the snapshot.";}
}
