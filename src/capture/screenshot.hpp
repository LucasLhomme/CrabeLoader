#pragma once
#include <windows.h>
#include <d3d9.h>
#include <string>
struct IDXGISwapChain;
namespace crabe_capture {
using Log=void(*)(const char*,...);
void capture(IDirect3DDevice9*,Log,const wchar_t* tag=L"DI2");
void capture11(IDXGISwapChain*,Log);
bool hotkey(HWND);
bool busy();
std::wstring lastSavedFile();
}
