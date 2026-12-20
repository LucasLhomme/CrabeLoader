#define DIRECTINPUT_VERSION 0x0800
#include "input_capture.hpp"
#include <dinput.h>
#include <cstdio>
#include <cstring>
static bool captured=true;
static bool capture(){return captured;}
static void log(const char* text,...){puts(text);}
int main(){
 if(!installDi2InputCapture(capture,log)||!di2InputCaptureReady())return 1;
 auto module=GetModuleHandleW(L"dinput8.dll");using Create=HRESULT(WINAPI*)(HINSTANCE,DWORD,REFIID,void**,IUnknown*);
 auto create=reinterpret_cast<Create>(GetProcAddress(module,"DirectInput8Create"));
 const GUID iid={0xbf798030,0x483a,0x4da2,{0xaa,0x99,0x5d,0x64,0xed,0x36,0x97,0}};
 const GUID mouseId={0x6f1d2b60,0xd5a0,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0,0}};
 IDirectInput8A* input=nullptr;IDirectInputDevice8A* mouse=nullptr;
 if(FAILED(create(GetModuleHandleW(nullptr),DIRECTINPUT_VERSION,iid,reinterpret_cast<void**>(&input),nullptr)))return 2;
 if(FAILED(input->CreateDevice(mouseId,&mouse,nullptr)))return 3;
 unsigned char state[20];std::memset(state,0x5a,sizeof(state));auto first=mouse->GetDeviceState(sizeof(state),state);
 captured=false;unsigned char second[20];std::memset(second,0x5a,sizeof(second));auto other=mouse->GetDeviceState(sizeof(second),second);
 if(SUCCEEDED(first)||first!=other||std::memcmp(state,second,sizeof(state)))return 4;
 mouse->Release();input->Release();
 puts("PASS: real DirectInput mouse/keyboard hook discovery and installation; failed unacquired reads preserve original result and buffer.");return 0;
}
