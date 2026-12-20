#pragma once
#include "mod_catalog.hpp"
#include <cstdint>
#include <optional>
#ifdef CRABELOADER_ENABLE_DI2
#include "engine/di2/bindings.hpp"
using Di2AssetLoad=crabe::engine::di2::LoadFn;
using Di2AssetAlloc=crabe::engine::di2::AllocateFn;
#else
using Di2AssetLoad=void*(__cdecl*)(const char*,std::uint32_t*,std::uintptr_t,std::uintptr_t,std::uintptr_t,std::uintptr_t);
using Di2AssetAlloc=void*(__cdecl*)(std::uint32_t);
#endif
using Di2AssetRead=std::optional<std::vector<unsigned char>>(*)(const char*,bool);
bool matchDi2AssetCode(const unsigned char* load,const unsigned char* alloc);
void* dispatchDi2Asset(const char* path,std::uint32_t* size,std::uintptr_t a,std::uintptr_t b,std::uintptr_t c,std::uintptr_t d,Di2AssetLoad original,Di2AssetAlloc alloc,Di2AssetRead read,Di2ModLog log);
bool installDi2EngineAssets(const std::filesystem::path& game,Di2ModLog log);
void drawDi2EngineAssetStats();

#ifdef CRABELOADER_ENABLE_DI2
void prepareDi2Vao(const std::vector<Di2Mod>& mods,Di2ModLog log);
#endif
