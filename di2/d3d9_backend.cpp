#include "d3d9_backend.hpp"
#include <windows.h>
#include <d3d9.h>
#include <atomic>
#include <MinHook.h>
#include "hook_runtime.hpp"
#include "cursor_policy.hpp"
#include "screenshot.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <cfloat>
#include <imgui_impl_dx9.h>
#include <imgui_impl_win32.h>
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND,UINT,WPARAM,LPARAM);
namespace crabe::presentation::d3d9 {
namespace {
using EndScene=HRESULT (WINAPI*)(IDirect3DDevice9*);
using Reset=HRESULT (WINAPI*)(IDirect3DDevice9*,D3DPRESENT_PARAMETERS*);
using Present=HRESULT (WINAPI*)(IDirect3DDevice9*,const RECT*,const RECT*,HWND,const RGNDATA*);
using SetCursor=BOOL (WINAPI*)(int,int);
using Clip=BOOL (WINAPI*)(const RECT*);
EndScene originalEndScene=nullptr;
Reset originalReset=nullptr;
Present originalPresent=nullptr;
SetCursor originalSetCursor=nullptr;Clip originalClip=nullptr;
decltype(&ShowWindow) originalShowWindow=nullptr;
using CreateDeviceFn=HRESULT (WINAPI*)(IDirect3D9*,UINT,D3DDEVTYPE,HWND,DWORD,D3DPRESENT_PARAMETERS*,IDirect3DDevice9**);
CreateDeviceFn originalCreateDevice=nullptr;
decltype(&SetWindowPos) originalSetWindowPos=nullptr;
using CreateExFn=HRESULT (WINAPI*)(IDirect3D9Ex*,UINT,D3DDEVTYPE,HWND,DWORD,D3DPRESENT_PARAMETERS*,D3DDISPLAYMODEEX*,IDirect3DDevice9Ex**);
CreateExFn originalCreateEx=nullptr;
unsigned hookCount=8;
void* sites[9]{};
Log logger=nullptr;Draw draw=nullptr;
SRWLOCK lock=SRWLOCK_INIT;
std::atomic<bool> open{false},captureMouse{false},captureKeyboard{false};
std::atomic<bool> menuMouse{true},focusUpdate{false};
std::atomic<bool> screenshotRequested{false};
std::atomic<HWND> inputWindow{nullptr};
RECT savedClip{};bool savedClipValid=false;
ImGuiContext* context=nullptr;
IDirect3DDevice9* activeDevice=nullptr;
HWND window=nullptr;WNDPROC originalWndProc=nullptr;
bool frameDrawn=false,initialized=false;
thread_local bool inUiCall=false;
// Never synchronously restore here. The window thread can be waiting for rendering.
bool isGameProxy(HWND hwnd) {
    DWORD pid=0;
    GetWindowThreadProcessId(hwnd,&pid);
    wchar_t name[64]{};
    return pid==GetCurrentProcessId() && GetClassNameW(hwnd,name,64) && !wcscmp(name,L"D3DProxyWindow");
}
BOOL CALLBACK lowerProxy(HWND hwnd,LPARAM) {
    if(isGameProxy(hwnd) && (GetWindowLongW(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST))
        SetWindowPos(hwnd,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
    return TRUE;
}
BOOL WINAPI positionGameWindow(HWND hwnd,HWND after,int x,int y,int width,int height,UINT flags) {
    if(hwnd && after==HWND_TOPMOST && !(flags&SWP_NOZORDER) && (hwnd==inputWindow.load() || isGameProxy(hwnd)))
        after=HWND_NOTOPMOST;
    return originalSetWindowPos(hwnd,after,x,y,width,height,flags);
}
BOOL WINAPI showGameWindow(HWND hwnd,int command) {
    if(hwnd && hwnd==inputWindow.load() &&
       (command==SW_MINIMIZE || command==SW_SHOWMINIMIZED ||
        command==SW_SHOWMINNOACTIVE || command==SW_FORCEMINIMIZE))
        return IsWindowVisible(hwnd);
    return originalShowWindow(hwnd,command);
}
bool pointerReleased() {
    HWND game=inputWindow.load();
    return game && (game!=GetForegroundWindow() || (open && menuMouse));
}
BOOL WINAPI setCursor(int x,int y) {
    if(pointerReleased())return TRUE;
    return originalSetCursor(x,y);
}
BOOL WINAPI clipCursor(const RECT* rectangle) {
    if(rectangle && pointerReleased())return TRUE;
    return originalClip(rectangle);
}
void applyMouseMode(bool opening) {
    if(opening) {
        const bool focused=inputWindow && inputWindow==GetForegroundWindow();
        savedClipValid=focused && GetClipCursor(&savedClip)!=FALSE;
        if(focused && originalClip)originalClip(nullptr);
    } else if(originalClip && savedClipValid) {
        if(savedClipValid && inputWindow==GetForegroundWindow())originalClip(&savedClip);
        else originalClip(nullptr);
        savedClipValid=false;
    }
    captureMouse=false;captureKeyboard=false;focusUpdate=true;
}
void toggleOverlay() {
    bool opening=!open.load();open=opening;
    if(opening)menuMouse=true;
    applyMouseMode(opening);
    if(logger)logger("D3D9 overlay %s (F5)",opening?"opened":"closed");
}
void toggleMouse() {
    if(!open)return;
    menuMouse=!menuMouse.load();applyMouseMode(menuMouse);
    if(logger)logger("F6 mouse mode: %s; overlay remains visible",menuMouse?"MENU":"GAME");
}

UINT normalizeWindowMessage=0;
// Keep monitor-sized borderless windows aligned without moving smaller or framed windows.
bool alignBorderless(HWND hwnd,RECT& bounds) {
    if(IsIconic(hwnd) || (GetWindowLongW(hwnd,GWL_STYLE)&(WS_CAPTION|WS_CHILD)))return false;
    MONITORINFO info{sizeof(info)};
    if(!GetMonitorInfoW(MonitorFromRect(&bounds,MONITOR_DEFAULTTONEAREST),&info))return false;
    const RECT& monitor=info.rcMonitor;
    if(bounds.right-bounds.left!=monitor.right-monitor.left ||
       bounds.bottom-bounds.top!=monitor.bottom-monitor.top || EqualRect(&bounds,&monitor))return false;
    bounds=monitor;
    return true;
}
LRESULT CALLBACK wndProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(normalizeWindowMessage && msg==normalizeWindowMessage) {
        EnumWindows(lowerProxy,0);
        RECT bounds{};
        if(GetWindowRect(hwnd,&bounds) && alignBorderless(hwnd,bounds))
            SetWindowPos(hwnd,nullptr,bounds.left,bounds.top,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
        if(GetWindowLongW(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST)
            SetWindowPos(hwnd,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        return 0;
    }
    if(msg==WM_WINDOWPOSCHANGING && lp) {
        auto pos=reinterpret_cast<WINDOWPOS*>(lp);
        RECT bounds{};
        if((pos->flags&(SWP_NOMOVE|SWP_NOSIZE))!=(SWP_NOMOVE|SWP_NOSIZE) && GetWindowRect(hwnd,&bounds)) {
            const LONG x=(pos->flags&SWP_NOMOVE)?bounds.left:pos->x;
            const LONG y=(pos->flags&SWP_NOMOVE)?bounds.top:pos->y;
            const LONG w=(pos->flags&SWP_NOSIZE)?bounds.right-bounds.left:pos->cx;
            const LONG h=(pos->flags&SWP_NOSIZE)?bounds.bottom-bounds.top:pos->cy;
            bounds={x,y,x+w,y+h};
            if(alignBorderless(hwnd,bounds)) {
                pos->flags&=~SWP_NOMOVE;
                pos->x=bounds.left;
                pos->y=bounds.top;
            }
        }
        if(!(pos->flags & SWP_NOZORDER) && pos->hwndInsertAfter==HWND_TOPMOST)
            pos->hwndInsertAfter=HWND_NOTOPMOST;
    }
    const bool losingFocus=(msg==WM_ACTIVATE && LOWORD(wp)==WA_INACTIVE) ||
        (msg==WM_ACTIVATEAPP && !wp) || msg==WM_KILLFOCUS;
    const bool background=losingFocus || (msg==WM_NCACTIVATE && !wp);
    if(msg==WM_ACTIVATEAPP && !wp && normalizeWindowMessage)PostMessageW(hwnd,normalizeWindowMessage,0,0);
    if(losingFocus && originalClip)originalClip(nullptr);
    if(background && (GetWindowLongW(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST))
        SetWindowPos(hwnd,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS);
    if(background && inUiCall)return DefWindowProcW(hwnd,msg,wp,lp);
    // SetCapture/ReleaseCapture and Win32 backend calls can synchronously
    // reenter this procedure on the render thread. Do not reacquire its lock.
    if(inUiCall)return originalWndProc?CallWindowProcW(originalWndProc,hwnd,msg,wp,lp):DefWindowProcW(hwnd,msg,wp,lp);
    if((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && wp==VK_F10){if(!(lp&(1L<<30)))screenshotRequested=true;return 0;}
    if((msg==WM_KEYUP || msg==WM_SYSKEYUP) && wp==VK_F10)return 0;
    if(open && msg==WM_KEYDOWN && wp==VK_F6){if(!(lp&(1L<<30)))toggleMouse();return 0;}
    if(open && msg==WM_KEYUP && wp==VK_F6)return 0;
    if(msg==WM_KEYDOWN && wp==VK_F5) {
        if(!(lp&(1L<<30)))toggleOverlay();
        return 0;
    }
    if(msg==WM_KEYUP && wp==VK_F5)return 0;
    AcquireSRWLockExclusive(&lock);
    inUiCall=true;
    if(context && open && menuMouse) {
        auto previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(context);
        ImGui_ImplWin32_WndProcHandler(hwnd,msg,wp,lp);ImGui::SetCurrentContext(previous);
    }
    auto previousProc=originalWndProc;
    inUiCall=false;
    ReleaseSRWLockExclusive(&lock);
    const bool mouse=msg>=WM_MOUSEFIRST && msg<=WM_MOUSELAST;
    const bool keyboard=(msg>=WM_KEYFIRST && msg<=WM_KEYLAST);
    if(open && menuMouse && (mouse || keyboard || msg==WM_INPUT)) {
        if(msg==WM_INPUT)DefWindowProcW(hwnd,msg,wp,lp);
        return 0;
    }
    // Windows and ImGui see deactivation. Do not synthesize activation, which
    // can cause DefWindowProc to reclaim keyboard focus from another app.
    if(background)return DefWindowProcW(hwnd,msg,wp,lp);
    return previousProc?CallWindowProcW(previousProc,hwnd,msg,wp,lp):DefWindowProcW(hwnd,msg,wp,lp);
}
void destroyContext() {
    if(!context)return;
    auto previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(context);
    if(window && originalWndProc && IsWindow(window) && reinterpret_cast<WNDPROC>(GetWindowLongPtrW(window,GWLP_WNDPROC))==wndProc)
        SetWindowLongPtrW(window,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(originalWndProc));
    ImGui_ImplDX9_Shutdown();ImGui_ImplWin32_Shutdown();ImGui::DestroyContext(context);
    ImGui::SetCurrentContext(previous==context?nullptr:previous);
    context=nullptr;activeDevice=nullptr;window=nullptr;inputWindow=nullptr;originalWndProc=nullptr;
}
bool setup(IDirect3DDevice9* device) {
    D3DDEVICE_CREATION_PARAMETERS cp{};
    if(FAILED(device->GetCreationParameters(&cp)) || !cp.hFocusWindow)return false;
    auto previous=ImGui::GetCurrentContext();
    context=ImGui::CreateContext();ImGui::SetCurrentContext(context);
    ImGui::GetIO().IniFilename=nullptr;
    ImGui::GetIO().ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    if(!ImGui_ImplWin32_Init(cp.hFocusWindow)) {
        ImGui::DestroyContext(context);context=nullptr;ImGui::SetCurrentContext(previous);return false;
    }
    if(!ImGui_ImplDX9_Init(device)) {
        ImGui_ImplWin32_Shutdown();ImGui::DestroyContext(context);context=nullptr;ImGui::SetCurrentContext(previous);return false;
    }
    SetLastError(0);
    auto old=SetWindowLongPtrW(cp.hFocusWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(&wndProc));
    if(!old) {
        ImGui_ImplDX9_Shutdown();ImGui_ImplWin32_Shutdown();ImGui::DestroyContext(context);context=nullptr;ImGui::SetCurrentContext(previous);
        if(logger)logger("D3D9 window hook failed: %lu",GetLastError());return false;
    }
    originalWndProc=reinterpret_cast<WNDPROC>(old);window=cp.hFocusWindow;inputWindow=window;activeDevice=device;
    ImGui::SetCurrentContext(previous);
    if(normalizeWindowMessage)PostMessageW(window,normalizeWindowMessage,0,0);
    IDirect3DSwapChain9* chain=nullptr;
    if(SUCCEEDED(device->GetSwapChain(0,&chain))) {
        D3DPRESENT_PARAMETERS pp{};
        if(SUCCEEDED(chain->GetPresentParameters(&pp)) && logger)
            logger("D3D9 actual windowed=%d target=%p",pp.Windowed,pp.hDeviceWindow);
        chain->Release();
    }
    if(logger)logger("D3D9 ImGui backend initialized: device=%p window=%p. F5 toggles overlay.",device,window);
    return true;
}
HRESULT WINAPI endScene(IDirect3DDevice9* device) {
    AcquireSRWLockExclusive(&lock);
    inUiCall=true;
    if(activeDevice && activeDevice!=device)destroyContext();
    if(!context)setup(device);
    if(context && !frameDrawn && SUCCEEDED(device->TestCooperativeLevel())) {
        frameDrawn=true;
        auto previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(context);
        ImGui_ImplDX9_NewFrame();ImGui_ImplWin32_NewFrame();
        IDirect3DSurface9* target=nullptr;D3DSURFACE_DESC desc{};
        if(SUCCEEDED(device->GetRenderTarget(0,&target))) {target->GetDesc(&desc);target->Release();}
        RECT client{};GetClientRect(window,&client);
        auto& io=ImGui::GetIO();
        // This ImGui DX9 backend uses DisplaySize directly. Convert input events
        // to render-target pixels when the client and game resolution differ.
        if(client.right>0 && client.bottom>0 && desc.Width && desc.Height) {
            const float sx=float(desc.Width)/client.right,sy=float(desc.Height)/client.bottom;
            for(auto& event:ImGui::GetCurrentContext()->InputEventsQueue)
                if(event.Type==ImGuiInputEventType_MousePos && event.MousePos.PosX!=-FLT_MAX) {
                    event.MousePos.PosX*=sx;event.MousePos.PosY*=sy;
                }
            io.DisplaySize=ImVec2(float(desc.Width),float(desc.Height));
            io.DisplayFramebufferScale=ImVec2(1,1);
        }
        const bool interactive=open && menuMouse;
        if(interactive) {io.ConfigFlags&=~(ImGuiConfigFlags_NoMouse|ImGuiConfigFlags_NoMouseCursorChange);io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;}
        else {io.ConfigFlags|=ImGuiConfigFlags_NoMouse|ImGuiConfigFlags_NoMouseCursorChange;io.ConfigFlags&=~ImGuiConfigFlags_NavEnableKeyboard;}
        if(focusUpdate.exchange(false))io.AddFocusEvent(interactive);
        io.MouseDrawCursor=interactive;
        if(interactive && inputWindow==GetForegroundWindow() && originalClip)originalClip(nullptr);
        ImGui::NewFrame();
        if(open && draw)draw();
        captureMouse=interactive && io.WantCaptureMouse;captureKeyboard=interactive && io.WantCaptureKeyboard;
        ImGui::Render();ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        ImGui::SetCurrentContext(previous);
    }
    inUiCall=false;ReleaseSRWLockExclusive(&lock);
    return originalEndScene(device);
}
HRESULT WINAPI present(IDirect3DDevice9* device,const RECT* src,const RECT* dst,HWND overrideWindow,const RGNDATA* dirty) {
    if(screenshotRequested.exchange(false) && logger)di2screenshot::capture(device,logger);
    const HRESULT result=originalPresent(device,src,dst,overrideWindow,dirty);
    AcquireSRWLockExclusive(&lock);frameDrawn=false;ReleaseSRWLockExclusive(&lock);
    return result;
}
// An exclusive D3D9 device loses its display when another app activates.
void windowedPresentation(D3DPRESENT_PARAMETERS* pp) {
    if(!pp || pp->Windowed)return;
    pp->Windowed=TRUE;
    pp->FullScreen_RefreshRateInHz=0;
    if(pp->PresentationInterval!=D3DPRESENT_INTERVAL_IMMEDIATE)
        pp->PresentationInterval=D3DPRESENT_INTERVAL_DEFAULT;
}
HRESULT WINAPI createGameDevice(IDirect3D9* api,UINT adapter,D3DDEVTYPE type,HWND focus,DWORD flags,
                                D3DPRESENT_PARAMETERS* pp,IDirect3DDevice9** out) {
    if(pp && !pp->Windowed && logger)logger("D3D9 switching exclusive display to windowed presentation");
    windowedPresentation(pp);
    return originalCreateDevice(api,adapter,type,focus,flags,pp,out);
}
HRESULT WINAPI createGameDeviceEx(IDirect3D9Ex* api,UINT adapter,D3DDEVTYPE type,HWND focus,DWORD flags,
                                  D3DPRESENT_PARAMETERS* pp,D3DDISPLAYMODEEX* mode,IDirect3DDevice9Ex** out) {
    if(logger)logger("D3D9Ex CreateDeviceEx requested windowed=%d",pp?pp->Windowed:-1);
    windowedPresentation(pp);
    return originalCreateEx(api,adapter,type,focus,flags,pp,pp && pp->Windowed?nullptr:mode,out);
}
HRESULT WINAPI reset(IDirect3DDevice9* device,D3DPRESENT_PARAMETERS* params) {
    AcquireSRWLockExclusive(&lock);
    if(context && activeDevice==device) {
        auto previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(context);
        ImGui_ImplDX9_InvalidateDeviceObjects();ImGui::SetCurrentContext(previous);
    }
    ReleaseSRWLockExclusive(&lock);
    // Reset may dispatch window messages; do not hold the UI lock across it.
    windowedPresentation(params);
    HRESULT result=originalReset(device,params);
    AcquireSRWLockExclusive(&lock);frameDrawn=false;
    if(SUCCEEDED(result) && context && activeDevice==device) {
        auto previous=ImGui::GetCurrentContext();ImGui::SetCurrentContext(context);
        ImGui_ImplDX9_CreateDeviceObjects();ImGui::SetCurrentContext(previous);
    }
    ReleaseSRWLockExclusive(&lock);
    if(logger)logger("D3D9 Reset result=0x%08lX",static_cast<unsigned long>(result));
    return result;
}
}
bool initialize(Log log,Draw callback) {
    if(initialized)return true;
    logger=log;draw=callback;
    auto module=GetModuleHandleW(L"d3d9.dll");
    if(!module) {
        // The game loads D3D9 dynamically after bootstrap. Resolve the system
        // library now, outside DllMain, rather than waiting for fullscreen.
        module=LoadLibraryExW(L"d3d9.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!module){if(logger)logger("D3D9 system-library load failed: %lu",GetLastError());return false;}
        if(logger)logger("D3D9 system library loaded for early discovery: %p",module);
    }
    using Create=IDirect3D9* (WINAPI*)(UINT);
    auto create=reinterpret_cast<Create>(GetProcAddress(module,"Direct3DCreate9"));
    if(!create){if(logger)logger("D3D9 Direct3DCreate9 export unavailable: %lu",GetLastError());return false;}
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"CrabeDI2D3D9Probe";
    const ATOM registered=RegisterClassW(&wc);
    HWND dummy=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,64,64,nullptr,nullptr,wc.hInstance,nullptr);
    if(!dummy){if(logger)logger("D3D9 discovery window creation failed: %lu",GetLastError());if(registered)UnregisterClassW(wc.lpszClassName,wc.hInstance);return false;}
    auto d3d=create(D3D_SDK_VERSION);IDirect3DDevice9* device=nullptr;
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=dummy;
    pp.BackBufferFormat=D3DFMT_UNKNOWN;pp.BackBufferWidth=64;pp.BackBufferHeight=64;
    HRESULT result=d3d?d3d->CreateDevice(D3DADAPTER_DEFAULT,D3DDEVTYPE_HAL,dummy,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,&device):E_FAIL;
    if(SUCCEEDED(result)) {
        auto vtable=*reinterpret_cast<void***>(device);
        sites[0]=vtable[42];sites[1]=vtable[16];sites[2]=vtable[17];
        sites[6]=(*reinterpret_cast<void***>(d3d))[16];
        device->Release();
    }
    if(d3d)d3d->Release();DestroyWindow(dummy);if(registered)UnregisterClassW(wc.lpszClassName,wc.hInstance);
    if(FAILED(result)){if(logger)logger("D3D9 discovery device failed: 0x%08lX",static_cast<unsigned long>(result));return false;}
    MH_STATUS status;if(!initializeHookRuntime(status))return false;
    normalizeWindowMessage=RegisterWindowMessageW(L"CrabeLoader.DI2.NormalizeWindow");
    auto user32=GetModuleHandleW(L"user32.dll");
    sites[3]=reinterpret_cast<void*>(GetProcAddress(user32,"SetCursorPos"));
    sites[4]=reinterpret_cast<void*>(GetProcAddress(user32,"ClipCursor"));
    sites[5]=reinterpret_cast<void*>(GetProcAddress(user32,"ShowWindow"));
    sites[7]=reinterpret_cast<void*>(GetProcAddress(user32,"SetWindowPos"));
    auto createEx=reinterpret_cast<HRESULT(WINAPI*)(UINT,IDirect3D9Ex**)>(GetProcAddress(module,"Direct3DCreate9Ex"));
    IDirect3D9Ex* ex=nullptr;
    hookCount=8;
    if(createEx && SUCCEEDED(createEx(D3D_SDK_VERSION,&ex))) {
        sites[8]=(*reinterpret_cast<void***>(ex))[20];
        ex->Release();
        hookCount=9;
    }
    void* detours[]={reinterpret_cast<void*>(&endScene),reinterpret_cast<void*>(&reset),reinterpret_cast<void*>(&present),reinterpret_cast<void*>(&setCursor),reinterpret_cast<void*>(&clipCursor),reinterpret_cast<void*>(&showGameWindow),reinterpret_cast<void*>(&createGameDevice),reinterpret_cast<void*>(&positionGameWindow),reinterpret_cast<void*>(&createGameDeviceEx)};
    void** originals[]={reinterpret_cast<void**>(&originalEndScene),reinterpret_cast<void**>(&originalReset),reinterpret_cast<void**>(&originalPresent),reinterpret_cast<void**>(&originalSetCursor),reinterpret_cast<void**>(&originalClip),reinterpret_cast<void**>(&originalShowWindow),reinterpret_cast<void**>(&originalCreateDevice),reinterpret_cast<void**>(&originalSetWindowPos),reinterpret_cast<void**>(&originalCreateEx)};
    unsigned created=0;
    for(;created<hookCount;++created) {
        status=MH_CreateHook(sites[created],detours[created],originals[created]);
        if(status!=MH_OK)break;
    }
    if(created==hookCount) {
        for(unsigned i=0;i<hookCount;++i)MH_QueueEnableHook(sites[i]);
        status=MH_ApplyQueued();
    }
    if(created!=hookCount || status!=MH_OK) {
        for(unsigned i=0;i<created;++i){MH_DisableHook(sites[i]);MH_RemoveHook(sites[i]);}
        if(logger)logger("D3D9 hooks refused/rolled back: %d",status);return false;
    }
    initialized=true;
    if(logger)logger("D3D9 rendering + background play v4 + cursor hooks installed. Awaiting first game frame.");
    return true;
}
bool visible(){return open;}
bool mouseInteractive(){return open && menuMouse;}
bool gameInputCaptured(){return di2ReleasePointer(open && menuMouse,inputWindow,GetForegroundWindow());}
void shutdown() {
    if(!initialized)return;
    if(open)toggleOverlay();
    for(unsigned i=0;i<hookCount;++i)MH_DisableHook(sites[i]);
    AcquireSRWLockExclusive(&lock);destroyContext();ReleaseSRWLockExclusive(&lock);
    for(unsigned i=0;i<hookCount;++i)MH_RemoveHook(sites[i]);
    initialized=false;open=false;captureMouse=false;captureKeyboard=false;
}
}
