#include "screenshot.hpp"
#include <algorithm>
#ifdef CRABELOADER_ENABLE_DI3
#include <d3d11.h>
#include <dxgi.h>
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <atomic>
#include <vector>
#include <thread>
#include <mutex>
#include <filesystem>
#include <cstring>
#include <cstdint>
#include <stdexcept>
namespace crabe_capture {
using Microsoft::WRL::ComPtr;
namespace {
std::atomic<bool> writing{false};std::atomic<unsigned> sequence{0};
std::mutex savedMutex;std::wstring savedFile;
HRESULT encode(const std::wstring& path,UINT width,UINT height,std::vector<unsigned char>& pixels){
 ComPtr<IWICImagingFactory> factory;ComPtr<IWICStream> stream;ComPtr<IWICBitmapEncoder> encoder;ComPtr<IWICBitmapFrameEncode> frame;
 HRESULT hr=CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory));
 if(SUCCEEDED(hr))hr=factory->CreateStream(&stream);
 if(SUCCEEDED(hr))hr=stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE);
 if(SUCCEEDED(hr))hr=factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder);
 if(SUCCEEDED(hr))hr=encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache);
 if(SUCCEEDED(hr))hr=encoder->CreateNewFrame(&frame,nullptr);
 if(SUCCEEDED(hr))hr=frame->Initialize(nullptr);
 if(SUCCEEDED(hr))hr=frame->SetSize(width,height);
 WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;
 if(SUCCEEDED(hr))hr=frame->SetPixelFormat(&format);
 if(SUCCEEDED(hr) && !IsEqualGUID(format,GUID_WICPixelFormat32bppBGRA))hr=WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
 if(SUCCEEDED(hr))hr=frame->WritePixels(height,width*4,UINT(pixels.size()),pixels.data());
 if(SUCCEEDED(hr))hr=frame->Commit();if(SUCCEEDED(hr))hr=encoder->Commit();return hr;
}
}
void save(std::vector<unsigned char> pixels, UINT width, UINT height, Log log, const wchar_t* tag){
  std::thread([pixels=std::move(pixels),width,height,log,tag]()mutable{
   HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
   try{
    if(FAILED(apartment))throw std::runtime_error("COM initialization failed");
    wchar_t executable[32768];DWORD count=GetModuleFileNameW(nullptr,executable,32768);
    if(!count || count==32768)throw std::runtime_error("game path unavailable");
    auto folder=std::filesystem::path(executable).parent_path()/"screenshots";std::filesystem::create_directories(folder);
    SYSTEMTIME t;GetLocalTime(&t);wchar_t name[160];
    swprintf_s(name,L"%ls-%04u%02u%02u-%02u%02u%02u-%03u-p%lu-%u.png",tag,t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,GetCurrentProcessId(),++sequence);
    auto path=folder/name;auto temp=path;temp+=L".tmp";
    HRESULT result=encode(temp.wstring(),width,height,pixels);
    if(SUCCEEDED(result) && MoveFileW(temp.c_str(),path.c_str())){
     {std::lock_guard<std::mutex> guard(savedMutex);savedFile=path.wstring();}
     log("Screenshot saved: %ls (%ux%u PNG)",path.c_str(),width,height);
    }else{log("Screenshot save failed: WIC=0x%08lX Win32=%lu",static_cast<unsigned long>(result),GetLastError());DeleteFileW(temp.c_str());}
   }catch(const std::exception& e){log("Screenshot failed: %s",e.what());}
   if(SUCCEEDED(apartment))CoUninitialize();writing=false;
  }).detach();
}
bool busy(){return writing;}
std::wstring lastSavedFile(){std::lock_guard<std::mutex> guard(savedMutex);return savedFile;}
void capture(IDirect3DDevice9* device,Log log,const wchar_t* tag){
 if(writing.exchange(true)){log("Screenshot skipped: previous capture still writing");return;}
 try{
  ComPtr<IDirect3DSurface9> source,resolved,system;
  HRESULT hr=device->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&source);
  D3DSURFACE_DESC desc{};if(SUCCEEDED(hr))hr=source->GetDesc(&desc);
  const bool rgba=desc.Format==D3DFMT_A8B8G8R8 || desc.Format==D3DFMT_X8B8G8R8;
  if(SUCCEEDED(hr) && desc.Format!=D3DFMT_A8R8G8B8 && desc.Format!=D3DFMT_X8R8G8B8 && !rgba)hr=D3DERR_INVALIDCALL;
  if(SUCCEEDED(hr) && (uint64_t(desc.Width)*desc.Height*4>256ull*1024*1024 || !desc.Width || !desc.Height))hr=E_OUTOFMEMORY;
  if(SUCCEEDED(hr) && desc.MultiSampleType!=D3DMULTISAMPLE_NONE){
   hr=device->CreateRenderTarget(desc.Width,desc.Height,desc.Format,D3DMULTISAMPLE_NONE,0,FALSE,&resolved,nullptr);
   if(SUCCEEDED(hr))hr=device->StretchRect(source.Get(),nullptr,resolved.Get(),nullptr,D3DTEXF_NONE);
   if(SUCCEEDED(hr))source=resolved;
  }
  if(SUCCEEDED(hr))hr=device->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&system,nullptr);
  if(SUCCEEDED(hr))hr=device->GetRenderTargetData(source.Get(),system.Get());
  D3DLOCKED_RECT locked{};if(SUCCEEDED(hr))hr=system->LockRect(&locked,nullptr,D3DLOCK_READONLY);
  if(FAILED(hr)){log("Screenshot readback failed: 0x%08lX format=%u",static_cast<unsigned long>(hr),unsigned(desc.Format));writing=false;return;}
  std::vector<unsigned char> pixels;
  try{
   pixels.resize(size_t(desc.Width)*desc.Height*4);
   if(locked.Pitch<int(desc.Width*4))throw std::runtime_error("invalid surface pitch");
   for(UINT y=0;y<desc.Height;++y){
    auto dst=pixels.data()+size_t(y)*desc.Width*4;
    memcpy(dst,static_cast<unsigned char*>(locked.pBits)+size_t(y)*locked.Pitch,desc.Width*4);
    for(UINT x=0;x<desc.Width;++x){if(rgba)std::swap(dst[x*4],dst[x*4+2]);dst[x*4+3]=255;}
   }
  }catch(...){system->UnlockRect();throw;}
  system->UnlockRect();
  save(std::move(pixels),desc.Width,desc.Height,log,tag);
 }catch(const std::exception& e){log("Screenshot capture failed: %s",e.what());writing=false;}
}

// Poll on the render thread; only the foreground game can request a capture.
bool hotkey(HWND hwnd){
 static std::atomic<bool> down{false};
 const bool now=(GetAsyncKeyState(VK_F10)&0x8000)!=0;
 const bool pressed=!down.exchange(now) && now;
 return pressed && hwnd && GetForegroundWindow()==hwnd;
}
#ifdef CRABELOADER_ENABLE_DI3
void capture11(IDXGISwapChain* chain,Log log){
 if(writing.exchange(true)){log("Screenshot skipped: previous capture still writing");return;}
 try {
  ComPtr<ID3D11Texture2D> source,resolved,staging;
  ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
  HRESULT hr=chain->GetBuffer(0,IID_PPV_ARGS(&source));
  if(FAILED(hr))throw std::runtime_error("GetBuffer failed");
  source->GetDevice(&device); device->GetImmediateContext(&context);
  D3D11_TEXTURE2D_DESC d{}; source->GetDesc(&d);
  const bool rgba=d.Format==DXGI_FORMAT_R8G8B8A8_UNORM || d.Format==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
  const bool bgra=d.Format==DXGI_FORMAT_B8G8R8A8_UNORM || d.Format==DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || d.Format==DXGI_FORMAT_B8G8R8X8_UNORM || d.Format==DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
  if(!rgba&&!bgra)throw std::runtime_error("unsupported DXGI backbuffer format");
  if(!d.Width||!d.Height||uint64_t(d.Width)*d.Height*4>256ull*1024*1024)throw std::runtime_error("invalid backbuffer size");
  auto copy=d; copy.SampleDesc.Count=1; copy.SampleDesc.Quality=0; copy.MipLevels=1; copy.ArraySize=1; copy.BindFlags=0; copy.MiscFlags=0; copy.CPUAccessFlags=0; copy.Usage=D3D11_USAGE_DEFAULT;
  if(d.SampleDesc.Count>1){
   if(FAILED(device->CreateTexture2D(&copy,nullptr,&resolved)))throw std::runtime_error("resolve texture failed");
   context->ResolveSubresource(resolved.Get(),0,source.Get(),0,d.Format); source=resolved;
  }
  copy.Usage=D3D11_USAGE_STAGING; copy.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  if(FAILED(device->CreateTexture2D(&copy,nullptr,&staging)))throw std::runtime_error("staging texture failed");
  context->CopySubresourceRegion(staging.Get(),0,0,0,0,source.Get(),0,nullptr);
  std::vector<unsigned char> pixels(size_t(d.Width)*d.Height*4);
  D3D11_MAPPED_SUBRESOURCE mapped{};
  if(FAILED(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped)))throw std::runtime_error("staging map failed");
  if(mapped.RowPitch<d.Width*4){context->Unmap(staging.Get(),0);throw std::runtime_error("invalid row pitch");}
  for(UINT y=0;y<d.Height;++y){auto dst=pixels.data()+size_t(y)*d.Width*4; memcpy(dst,static_cast<unsigned char*>(mapped.pData)+size_t(y)*mapped.RowPitch,d.Width*4);for(UINT x=0;x<d.Width;++x){if(rgba)std::swap(dst[x*4],dst[x*4+2]);dst[x*4+3]=255;}}
  context->Unmap(staging.Get(),0);
  save(std::move(pixels),d.Width,d.Height,log,L"DI3");
 }catch(const std::exception& e){log("Screenshot capture failed: %s",e.what());writing=false;}
}
#endif
}
