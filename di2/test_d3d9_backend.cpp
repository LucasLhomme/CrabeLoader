#include "d3d9_backend.hpp"
#include <windows.h>
#include <d3d9.h>
#include <imgui.h>
#include <cstdio>
#include <cstdarg>
#include "hook_runtime.hpp"
#include "cursor_policy.hpp"
#include "screenshot.hpp"
#include <fstream>
#include <filesystem>
using TestFunction=int(__cdecl*)(int);
static TestFunction originalTest=nullptr;
static unsigned hookCalls=0;
__declspec(noinline) static int __cdecl testTarget(int input){volatile int value=input;return value*3+2;}
static int __cdecl testDetour(int input){++hookCalls;return originalTest(input)+1;}
static unsigned draws=0;
static bool resized=false,resizeSeen=false;
static void logger(const char* format,...) {va_list args;va_start(args,format);vprintf(format,args);va_end(args);puts("");}
static void draw(){++draws;if(resized)resizeSeen=ImGui::GetIO().DisplaySize.x==800 && ImGui::GetIO().DisplaySize.y==600;ImGui::Begin("Test");ImGui::TextUnformatted("D3D9 smoke test");ImGui::End();}
static unsigned inactive=0;
static LRESULT CALLBACK gameProc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_KILLFOCUS || (msg==WM_NCACTIVATE && !wp) || (msg==WM_ACTIVATEAPP && !wp) || (msg==WM_ACTIVATE && LOWORD(wp)==WA_INACTIVE))++inactive;
    return DefWindowProcW(w,msg,wp,lp);
}
int main() {
    HWND game=reinterpret_cast<HWND>(1),other=reinterpret_cast<HWND>(2);
    if(!di2ReleasePointer(true,game,game) || di2ReleasePointer(false,game,game) || di2ReleasePointer(true,game,other) || di2ReleasePointer(true,nullptr,nullptr))return 13;
    WNDCLASSW wc{};wc.lpfnWndProc=gameProc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"CrabeD3D9TestHost";
    RegisterClassW(&wc);
    HWND window=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,640,480,nullptr,nullptr,wc.hInstance,nullptr);
    if(!window)return 2;
    // Match ASI bootstrap: discover rendering hooks before game device creation.
    printf("D3D9 module before backend initialization: %p\n",GetModuleHandleW(L"d3d9.dll"));
    if(GetModuleHandleW(L"d3d9.dll"))return 8; // This regression test must exercise late library loading.
    if(!crabe::presentation::d3d9::initialize(logger,draw))return 4;
    MH_STATUS status;
    if(!initializeHookRuntime(status) || status!=MH_ERROR_ALREADY_INITIALIZED)return 9;
    if(MH_CreateHook(reinterpret_cast<void*>(&testTarget),reinterpret_cast<void*>(&testDetour),reinterpret_cast<void**>(&originalTest))!=MH_OK)return 10;
    if(MH_EnableHook(reinterpret_cast<void*>(&testTarget))!=MH_OK)return 11;
    TestFunction volatile callTarget=&testTarget;
    if(callTarget(4)!=15 || hookCalls!=1)return 12;
    using Create=IDirect3D9* (WINAPI*)(UINT);
    auto create=reinterpret_cast<Create>(GetProcAddress(GetModuleHandleW(L"d3d9.dll"),"Direct3DCreate9"));
    auto d3d=create?create(D3D_SDK_VERSION):nullptr;if(!d3d)return 2;
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=FALSE;pp.FullScreen_RefreshRateInHz=60;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=window;pp.BackBufferFormat=D3DFMT_UNKNOWN;pp.BackBufferWidth=640;pp.BackBufferHeight=480;
    auto makeEx=reinterpret_cast<HRESULT(WINAPI*)(UINT,IDirect3D9Ex**)>(GetProcAddress(GetModuleHandleW(L"d3d9.dll"),"Direct3DCreate9Ex"));
    IDirect3D9Ex* ex=nullptr;
    if(makeEx && SUCCEEDED(makeEx(D3D_SDK_VERSION,&ex))) {
        auto params=pp;
        D3DDISPLAYMODEEX mode{};mode.Size=sizeof(mode);
        IDirect3DDevice9Ex* extended=nullptr;
        if(FAILED(ex->CreateDeviceEx(0,D3DDEVTYPE_HAL,window,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&params,&mode,&extended)) || !params.Windowed)return 34;
        extended->Release();ex->Release();
    }
    IDirect3DDevice9* device=nullptr;
    HRESULT hr=d3d->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,&device);
    if(FAILED(hr)){printf("Device unavailable %08lx\n",static_cast<unsigned long>(hr));return 3;}
    if(!pp.Windowed || pp.FullScreen_RefreshRateInHz)return 33;
    for(unsigned i=0;i<10;++i) {
        device->Clear(0,nullptr,D3DCLEAR_TARGET,0xff202020,1,0);
        if(FAILED(device->BeginScene()))return 5;
        device->EndScene();device->Present(nullptr,nullptr,nullptr,nullptr);
        if(i==0) {
            inactive=0;
            SendMessageW(window,WM_ACTIVATEAPP,FALSE,0);
            SendMessageW(window,WM_ACTIVATE,WA_INACTIVE,0);
            SendMessageW(window,WM_KILLFOCUS,0,0);
            SendMessageW(window,WM_NCACTIVATE,FALSE,0);
            if(inactive)return 30;
            SetWindowPos(window,HWND_TOPMOST,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE);
            if(GetWindowLongW(window,GWL_EXSTYLE)&WS_EX_TOPMOST)return 32;
            ShowWindow(window,SW_SHOWMINNOACTIVE);
            if(IsIconic(window))return 31;
            SendMessageW(window,WM_KEYDOWN,VK_F5,0);
        }
        if(i==2) {
            SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(30,30));
            SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(30,30));
            SendMessageW(window,WM_KEYDOWN,VK_F10,0);
            SendMessageW(window,WM_KEYDOWN,VK_F10,1L<<30); // Held-key repeat must not queue another shot.
            SendMessageW(window,WM_KEYUP,VK_F10,0);
        }
        if(i==3) {
            SendMessageW(window,WM_KEYDOWN,VK_F6,0);
            if(!crabe::presentation::d3d9::visible() || crabe::presentation::d3d9::mouseInteractive())return 14;
            SendMessageW(window,WM_KEYDOWN,VK_F6,1L<<30);
            if(crabe::presentation::d3d9::mouseInteractive())return 15;
            SendMessageW(window,WM_KEYUP,VK_F6,0);
        }
        if(i==5) {
            SendMessageW(window,WM_KEYDOWN,VK_F6,0);
            if(!crabe::presentation::d3d9::visible() || !crabe::presentation::d3d9::mouseInteractive())return 16;
        }
        if(i==4) {
            pp.BackBufferWidth=800;pp.BackBufferHeight=600;resized=true;
            hr=device->Reset(&pp);if(FAILED(hr))return 6;
        }
        MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
    }
    for(unsigned wait=0;wait<500 && di2screenshot::busy();++wait)Sleep(10);
    std::ifstream png(std::filesystem::path(di2screenshot::lastSavedFile()),std::ios::binary);
    unsigned char header[24]{};png.read(reinterpret_cast<char*>(header),sizeof(header));
    bool screenshot=png.gcount()==24 && header[0]==137 && header[1]=='P' && header[2]=='N' && header[3]=='G' &&
        header[16]==0 && header[17]==0 && header[18]==2 && header[19]==128 && header[20]==0 && header[21]==0 && header[22]==1 && header[23]==224;
    const bool pass=draws==9 && resizeSeen && screenshot && crabe::presentation::d3d9::visible();
    SendMessageW(window,WM_KEYDOWN,VK_F5,0);
    MONITORINFO mi{sizeof(mi)};
    if(!GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTOPRIMARY),&mi))return 35;
    auto m=mi.rcMonitor;
    SetWindowLongW(window,GWL_STYLE,WS_POPUP);
    SetWindowPos(window,nullptr,m.left+100,m.top+20,m.right-m.left,m.bottom-m.top,
                 SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    RECT actual{};
    if(!GetWindowRect(window,&actual) || !EqualRect(&actual,&m))return 36;
    SetWindowPos(window,nullptr,m.left+100,m.top+20,640,480,SWP_NOZORDER|SWP_NOACTIVATE);
    if(!GetWindowRect(window,&actual) || actual.left!=m.left+100 || actual.top!=m.top+20)return 37;
    crabe::presentation::d3d9::shutdown();
    MH_DisableHook(reinterpret_cast<void*>(&testTarget));MH_RemoveHook(reinterpret_cast<void*>(&testTarget));
    device->Release();d3d->Release();DestroyWindow(window);UnregisterClassW(wc.lpszClassName,wc.hInstance);
    printf("D3D9 smoke test: draws=%u, resize=%d, PNG=%d, second hook calls=%u, cursor focus policy + reset + mouse + F5/F10 + shutdown %s\n",draws,resizeSeen,screenshot,hookCalls,pass?"PASS":"FAIL");return pass?0:7;
}
