// SPDX-License-Identifier: GPL-3.0-only
#include "loader/backend.hpp"
#include "di1/engine.hpp"
#include <atomic>
#include <cwchar>

#ifdef CRABELOADER_ENABLE_DI3
extern "C" BOOL WINAPI CrabeDi3Lifecycle(HMODULE, DWORD, LPVOID);
extern "C" void __cdecl CrabeDi3Bootstrap();
#endif

namespace {
HMODULE plugin{};
std::atomic<bool> initialized{};
#ifdef CRABELOADER_ENABLE_DI3
bool di3Attached{};
#endif

crabe::loader::GameVersion detect(HMODULE host)
{
    using namespace crabe::loader;
    if (!host) return GameVersion::unsupported;
    const auto* base = reinterpret_cast<const unsigned char*>(host);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < sizeof(IMAGE_DOS_HEADER) ||
        dos->e_lfanew > 0x1000 - sizeof(IMAGE_NT_HEADERS32)) return GameVersion::unsupported;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return GameVersion::unsupported;

    const auto version = identifyVersion(nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage);
    wchar_t path[32768]{};
    const DWORD length = GetModuleFileNameW(host, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path)) return GameVersion::unsupported;
    const wchar_t* slash = std::wcsrchr(path, L'\\');
    const wchar_t* filename = slash ? slash + 1 : path;
    const auto* profile = crabe::engine::identify(nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage);
    return profile && _wcsicmp(filename, profile->filename) == 0 ? version : GameVersion::unsupported;
}
}

extern "C" void WINAPI InitializeASI()
{
    using namespace crabe::loader;
    if (initialized.exchange(true)) return;
    const HMODULE host = GetModuleHandleW(nullptr);
    switch (detect(host)) {
    case GameVersion::di1:
        if (crabe::di1::supportedBuild(host)) Di1Backend::initialize(plugin, host);
        else OutputDebugStringW(L"CrabeLoader: DI1 build validation failed.");
        break;
    case GameVersion::di2:
#ifdef CRABELOADER_ENABLE_DI2
        Di2Backend::initialize(plugin, host);
#else
        OutputDebugStringW(L"CrabeLoader: DI2 detected. Backend unavailable in this build.");
#endif
        break;
    case GameVersion::di3:
#ifdef CRABELOADER_ENABLE_DI3
        if (di3Attached) CrabeDi3Bootstrap();
#else
        OutputDebugStringW(L"CrabeLoader: DI3 detected. Backend unavailable in this build.");
#endif
        break;
    default:
        OutputDebugStringW(L"CrabeLoader: unrecognized executable.");
        break;
    }
}

extern "C" void __cdecl CrabeLoaderBootstrap() { InitializeASI(); }

BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        plugin = module;
#ifdef CRABELOADER_ENABLE_DI3
        if (detect(GetModuleHandleW(nullptr)) == crabe::loader::GameVersion::di3) {
            di3Attached = CrabeDi3Lifecycle(module, reason, reserved) != FALSE;
            return di3Attached ? TRUE : FALSE;
        }
#endif
        // Preserve early initialization for ASI loaders that only call LoadLibrary.
        // DI2 requires the explicit bootstrap outside the loader lock.
        if (detect(GetModuleHandleW(nullptr)) == crabe::loader::GameVersion::di1) InitializeASI();
    }
    #ifdef CRABELOADER_ENABLE_DI3
    if (reason == DLL_PROCESS_DETACH && di3Attached) return CrabeDi3Lifecycle(module, reason, reserved);
    #endif
    return TRUE;
}
