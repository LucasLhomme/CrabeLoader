// Adapted from CrabeLoader 3.0 presentation/dinput_hook.cpp (LucasLhomme).
#define DIRECTINPUT_VERSION 0x0800
#include "input_capture.hpp"
#include "input_capture_policy.hpp"
#include <dinput.h>
#include <MinHook.h>
#include <vector>
namespace {
const GUID sysKeyboard={0x6f1d2b61,0xd5a0,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0,0}};
const GUID sysMouse={0x6f1d2b60,0xd5a0,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0,0}};
const GUID iidInput={0xbf798030,0x483a,0x4da2,{0xaa,0x99,0x5d,0x64,0xed,0x36,0x97,0}};
using Create=HRESULT(WINAPI*)(HINSTANCE,DWORD,REFIID,void**,IUnknown*);
using State=HRESULT(WINAPI*)(IDirectInputDevice8A*,DWORD,void*);
using Data=HRESULT(WINAPI*)(IDirectInputDevice8A*,DWORD,DIDEVICEOBJECTDATA*,DWORD*,DWORD);
State originalState{},originalMouseState{};Data originalData{},originalMouseData{};
Di2CapturePredicate predicate{};Di2CapturePolicy policy;bool ready=false;
bool isInput(IDirectInputDevice8A* device,bool& mouse){DIDEVCAPS caps{};caps.dwSize=sizeof(caps);if(FAILED(device->GetCapabilities(&caps)))return false;auto type=GET_DIDEVICE_TYPE(caps.dwDevType);mouse=type==DI8DEVTYPE_MOUSE;return mouse||type==DI8DEVTYPE_KEYBOARD;}
HRESULT stateRead(State original,IDirectInputDevice8A* self,DWORD size,void* data){auto result=original(self,size,data);if(SUCCEEDED(result)){bool mouse;if(isInput(self,mouse))policy.state(mouse,predicate&&predicate(),data,size);}return result;}
HRESULT dataRead(Data original,IDirectInputDevice8A* self,DWORD stride,DIDEVICEOBJECTDATA* data,DWORD* count,DWORD flags){
 bool mouse=false;bool recognized=isInput(self,mouse);bool captured=recognized&&predicate&&predicate();
 // Consume captured PEEK events too, so they cannot leak after menu closure.
 auto result=original(self,stride,data,count,captured&&data?(flags&~DIGDD_PEEK):flags);
 if(SUCCEEDED(result)&&recognized)policy.buffered(mouse,captured,data,stride,reinterpret_cast<unsigned*>(count));return result;
}
HRESULT WINAPI stateHook(IDirectInputDevice8A* self,DWORD size,void* data){return stateRead(originalState,self,size,data);}
HRESULT WINAPI mouseStateHook(IDirectInputDevice8A* self,DWORD size,void* data){return stateRead(originalMouseState,self,size,data);}
HRESULT WINAPI dataHook(IDirectInputDevice8A* self,DWORD stride,DIDEVICEOBJECTDATA* data,DWORD* count,DWORD flags){return dataRead(originalData,self,stride,data,count,flags);}
HRESULT WINAPI mouseDataHook(IDirectInputDevice8A* self,DWORD stride,DIDEVICEOBJECTDATA* data,DWORD* count,DWORD flags){return dataRead(originalMouseData,self,stride,data,count,flags);}
}
bool installDi2InputCapture(Di2CapturePredicate capture,Di2CaptureLog log){
 if(ready)return true;predicate=capture;auto module=GetModuleHandleW(L"dinput8.dll");if(!module)module=LoadLibraryW(L"dinput8.dll");
 auto create=module?reinterpret_cast<Create>(GetProcAddress(module,"DirectInput8Create")):nullptr;if(!create){if(log)log("DirectInput capture: factory unavailable");return false;}
 IDirectInput8A* input=nullptr;if(FAILED(create(GetModuleHandleW(nullptr),DIRECTINPUT_VERSION,iidInput,reinterpret_cast<void**>(&input),nullptr))||!input)return false;
 IDirectInputDevice8A* keyboard=nullptr,*mouse=nullptr;input->CreateDevice(sysKeyboard,&keyboard,nullptr);input->CreateDevice(sysMouse,&mouse,nullptr);
 auto slot=[](void* object,int index)->void*{return object?(*reinterpret_cast<void***>(object))[index]:nullptr;};
 auto ks=slot(keyboard,9),kd=slot(keyboard,10),ms=slot(mouse,9),md=slot(mouse,10);
 if(mouse)mouse->Release();if(keyboard)keyboard->Release();input->Release();
 if(!ks||!kd||!ms||!md){if(log)log("DirectInput capture: device discovery failed");return false;}
 auto status=MH_Initialize();if(status!=MH_OK&&status!=MH_ERROR_ALREADY_INITIALIZED)return false;
 struct Hook{void* target;void* replacement;void** original;};
 std::vector<Hook> hooks={{ks,reinterpret_cast<void*>(stateHook),reinterpret_cast<void**>(&originalState)},{kd,reinterpret_cast<void*>(dataHook),reinterpret_cast<void**>(&originalData)}};
 if(ms!=ks)hooks.push_back({ms,reinterpret_cast<void*>(mouseStateHook),reinterpret_cast<void**>(&originalMouseState)});
 if(md!=kd)hooks.push_back({md,reinterpret_cast<void*>(mouseDataHook),reinterpret_cast<void**>(&originalMouseData)});
 std::vector<void*> made;
 for(auto& hook:hooks){if(MH_CreateHook(hook.target,hook.replacement,hook.original)!=MH_OK){for(auto p:made)MH_RemoveHook(p);if(log)log("DirectInput capture: hook creation failed; rolled back");return false;}made.push_back(hook.target);}
 for(auto p:made)if(MH_EnableHook(p)!=MH_OK){for(auto q:made){MH_DisableHook(q);MH_RemoveHook(q);}if(log)log("DirectInput capture: hook enable failed; rolled back");return false;}
 ready=true;if(log)log("DirectInput keyboard/mouse capture active; menu mode suppresses state and buffered reads");return true;
}
bool di2InputCaptureReady(){return ready;}
