#include "audio_browser.hpp"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
template<class T>T api(HMODULE module,const char* name){auto p=GetProcAddress(module,name);if(!p){printf("Missing %s\n",name);exit(90);}return reinterpret_cast<T>(p);}
using Create=int(WINAPI*)(void**);using GetSystem=int(WINAPI*)(void*,void**);using Output=int(WINAPI*)(void*,int);
using Init=int(WINAPI*)(void*,int,unsigned,void*,unsigned);using Media=int(WINAPI*)(void*,const char*);
using Load=int(WINAPI*)(void*,const char*,void*,void**);using Release=int(WINAPI*)(void*);
int main(int argc,char**argv){
 if(argc!=4)return 99;SetDllDirectoryW(L"G:\\Games\\Disney Infinity 2.0");
 auto fm=LoadLibraryW(L"G:\\Games\\Disney Infinity 2.0\\fmodex.dll"),ev=LoadLibraryW(L"G:\\Games\\Disney Infinity 2.0\\fmod_event.dll");if(!fm||!ev)return 98;
 void* events=nullptr,*core=nullptr,*project=nullptr;
 if(api<Create>(ev,"FMOD_EventSystem_Create")(&events))return 1;
 if(api<GetSystem>(ev,"FMOD_EventSystem_GetSystemObject")(events,&core))return 2;
 if(api<Output>(fm,"FMOD_System_SetOutput")(core,2))return 3;
 if(api<Init>(ev,"FMOD_EventSystem_Init")(events,32,0,nullptr,0))return 4;
 if(api<Media>(ev,"FMOD_EventSystem_SetMediaPath")(events,argv[1]))return 5;
 if(api<Load>(ev,"FMOD_EventSystem_Load")(events,argv[2],nullptr,&project))return 6;
 di2audio::Backend browser;if(!browser.refresh(events)){puts(browser.snapshot().status.c_str());return 7;}
 printf("Projects: %zu, bank refs: %zu\n",browser.snapshot().projects.size(),browser.snapshot().banks.size());
 if(browser.snapshot().projects.empty())return 8;
 for(auto&p:browser.snapshot().projects)printf("Project %s events %d\n",p.name.c_str(),p.events);
 for(auto&b:browser.snapshot().banks)printf("Bank %s\n",b.name.c_str());
 if(!browser.openBank(events,argv[3])){puts(browser.snapshot().status.c_str());return 9;}
 if(browser.snapshot().samples.size()!=189)return 10;
 if(browser.snapshot().samples[53].name!="TRS0100")return 11;
 if(!browser.play(events,53,0.25f)){puts(browser.snapshot().status.c_str());return 12;}
 browser.stop();
 if(browser.play(events,999999,.5f))return 13;
 browser.close();if(!browser.snapshot().samples.empty())return 14;
 if(!browser.refresh(events))return 15;
 browser.close();api<Release>(ev,"FMOD_EventSystem_Release")(events);
 puts("PASS: native FMOD loaded-project/bank enumeration, 189 sample names, NOSOUND preview start/stop, invalid index rejection, close and refresh.");return 0;
}
