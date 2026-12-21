/*
** CrabeLoader
** File description:
** The DLL entry point: starts the loader thread and finishes installing the crash reporter.
** SymInitialize enumerates modules, which deadlocks under the loader lock, so it happens here.
** Built as CrabeLoader.asi, started by the dinput8.dll bootstrap or any ASI loader.
**
** Authors: @LucasLhomme
*/

#include "infrastructure/runtime/proxy.hpp"
#include <windows.h>
#include <array>
#include <filesystem>
#include <format>
#include <mutex>
#include <thread>
#include <string>
#include "shared/logger.hpp"
#include "shared/build_info.hpp"
#include "shared/version.hpp"
#include "application/loader/loader.hpp"
#include "application/plugins/plugin_api.hpp"
#include "domain/runtime/config.hpp"
#include "domain/game_profile.hpp"
#include "infrastructure/runtime/asi_loader.hpp"
#include "infrastructure/diagnostics/crash_reporter.hpp"
#include "infrastructure/engine/engine_resolution.hpp"
#include "infrastructure/hooking/entry_point_hook.hpp"
#include "infrastructure/hooking/hook_registry.hpp"
#include "infrastructure/runtime/loader_instance.hpp"
#include "infrastructure/vfs/vfs_hook.hpp"
#include "infrastructure/vfs/vfs_override_manager.hpp"
#include "presentation/render/render_hook.hpp"

namespace {
    // Returns the folder of the game's executable, or the current folder if Windows cannot name it.
    std::filesystem::path executableDirectory() {
        std::wstring path(MAX_PATH, L'\0');
        while (true) {
            const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (length == 0)
                return std::filesystem::current_path();
            if (length < path.size()) {
                path.resize(length);
                return std::filesystem::path(path).parent_path();
            }
            path.resize(path.size() * 2);
        }
    }

    // Narrows a module name for the log, which is UTF-8; a character outside ASCII becomes '?'.
    std::string asciiName(std::wstring_view name) {
        std::string out;
        out.reserve(name.size());
        for (const wchar_t c : name)
            out.push_back(c < 0x80 ? static_cast<char>(c) : '?');
        return out;
    }
}

// Opens loader.log next to the game's executable, wherever this DLL itself was loaded from: an ASI
// loader may load CrabeLoader.asi from scripts/ or plugins/, and the log and Crabe/ stay in one place.
void initLogger(HMODULE hModule) {
    crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
    logger.setLogFile((executableDirectory() / "loader.log").string());
    logger.setLogLevel(crabe::shared::LogLevel::DEBUG);
    logger.info("CrabeLoader v{} initialized (built {}, commit {}, loaded as {}).",
                crabe::build::label(), crabe::build::time(), crabe::build::commit(),
                asciiName(crabe::infrastructure::moduleFileName(hModule)));
}

// Completes crash reporter initialization outside the loader lock and binds the active game profile.
void initCrashReporting() {
    crabe::infrastructure::CrashReporter::completeInstall();

    const crabe::domain::GameProfile* profile = crabe::domain::activeProfile();
    const crabe::domain::PeIdentity identity = crabe::domain::runningGameIdentity();

    crabe::infrastructure::CrashReporter::setGameProfile(
        profile ? profile->id : std::string_view{},
        profile ? profile->displayName : std::string_view{},
        identity.timeDateStamp, identity.sizeOfImage, identity.checkSum);
}

namespace {
    bool g_forwardOnly = false;
    bool g_asiOnScriptThread = false;
    std::filesystem::path g_gameRoot;
    std::once_flag g_asiOnce;
    std::once_flag g_vfsOnce;
}

// Reserves the core Lua hook targets in HookRegistry before any .asi plugin can run.
void reserveCoreLuaHooks() {
    const crabe::domain::GameProfile* profile = crabe::domain::activeProfile();
    if (!profile) {
        crabe::shared::Logger::getInstance().debug(
            "HookRegistry: no active game profile; core Lua hook targets will be claimed at LuaCall init.");
        return;
    }

    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (!base)
        return;

    constexpr std::array<std::string_view, 3> kReservedLuaSymbols = {
        "luaL_loadfile",
        "luaL_loadbuffer",
        "lua_pcall",
    };

    crabe::infrastructure::HookRegistry& registry = crabe::infrastructure::coreRegistry();
    for (const std::string_view symbol : kReservedLuaSymbols) {
        const std::uint32_t rva = profile->luaSymbolRva(symbol);
        if (rva == crabe::domain::kUnmeasured) {
            crabe::shared::Logger::getInstance().warning(
                "HookRegistry: profile '{}' has no measured RVA for '{}'; cannot reserve it before ASI startup.",
                profile->id, symbol);
            continue;
        }
        registry.reserveAddress(crabe::infrastructure::kLuaCoreOwner,
                                std::format("LuaCall::{}", symbol),
                                base + rva);
    }
}

// Loads the .asi plugins of the folder holding the game's executable, then hands the plugin API to each
// one that exports CrabePluginInit. Runs once: a second caller waits until the first one has finished.
void loadAsiPlugins() {
    std::call_once(g_asiOnce, [] {
        crabe::infrastructure::CrashReporter::pushBreadcrumb("main: loading .asi plugins");
        crabe::infrastructure::AsiLoader& loader = crabe::infrastructure::AsiLoader::get();
        loader.loadAll(g_gameRoot);
        crabe::application::PluginApi::get().startPlugins(loader.records());
    });
}

// Indexes VFS mod overrides and installs Win32 file hooks once, outside the loader lock.
void initEarlyVfs() {
    std::call_once(g_vfsOnce, [] {
        crabe::infrastructure::CrashReporter::pushBreadcrumb("main: early VFS init");
        const std::filesystem::path root =
            g_gameRoot.empty() ? executableDirectory() : g_gameRoot;
        const crabe::domain::Config earlyConfig = crabe::domain::Config::peek(root);
        crabe::infrastructure::VfsOverrideManager::get().initialize(root);
        if (!crabe::infrastructure::VfsHook::get().initialize(earlyConfig.looseOverPacked())) {
            crabe::shared::Logger::getInstance().warning(
                "main: early VFS hook installation failed; Loader::initialize() will retry.");
        }
    });
}

// Called by the bootstrap dinput8.dll right after it loaded this file at the game's entry point, outside
// the loader lock and before any game code: VFS hooks and .asi plugins start synchronously before game I/O.
extern "C" __declspec(dllexport) void __cdecl CrabeLoaderBootstrap() {
    if (!g_forwardOnly) {
        initEarlyVfs();
        loadAsiPlugins();
    }
}

void initMain() {
    crabe::infrastructure::CrashReporter::declareThreadRole(
        crabe::infrastructure::ThreadRole::Script);
    crabe::infrastructure::CrashReporter::pushBreadcrumb("main: script thread started");

    initEarlyVfs();
    initCrashReporting();

    if (g_asiOnScriptThread)
        loadAsiPlugins();

    crabe::application::Loader::get().initialize();
}

// Loads .asi plugins just before the game's entry point when the game imported this DLL at startup.
// Loaded later (by the bootstrap or another ASI loader), they load from the script thread, unless the
// bootstrap calls CrabeLoaderBootstrap first, which it does before the game's code runs.
void scheduleAsiPlugins(bool loadedAtStartup) {
    g_gameRoot = executableDirectory();
    if (loadedAtStartup && crabe::infrastructure::runBeforeEntryPoint(&loadAsiPlugins))
        return;
    if (loadedAtStartup)
        crabe::shared::Logger::getInstance().warning(
            "AsiLoader: could not run before the game's entry point; .asi plugins load from the loader thread.");
    g_asiOnScriptThread = true;
}

// Starts the loader when this DLL is loaded, unless another copy of CrabeLoader outranks it.
// A copy that steps aside starts nothing, so a folder still holding a 1.x bink2w32.dll loader and
// CrabeLoader.asi runs exactly one loader.
bool APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_forwardOnly = !crabe::infrastructure::outrankingLoaderCopy(hModule).empty();
        if (g_forwardOnly)
            return TRUE;
        DisableProcessWindowsGhosting();
        initLogger(hModule);
        crabe::presentation::RenderHook::installEarlyDelayLoadHook();
        crabe::infrastructure::EngineResolution::get().initialize();

        const std::string crashFolder = (executableDirectory() / "Crabe").string();
        crabe::infrastructure::CrashReporter::install(crashFolder.c_str());
        crabe::infrastructure::CrashReporter::pushBreadcrumb("main: DLL_PROCESS_ATTACH");

        crabe::shared::Logger::getInstance().info(
            "CrabeLoader: crash reports and minidumps will be written to '{}'.", crashFolder);

        crabe::shared::Logger::getInstance().debug("CrabeLoader DLL loaded.");
        reserveCoreLuaHooks();
        scheduleAsiPlugins(lpReserved != nullptr);
        std::thread(initMain).detach();
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH && !g_forwardOnly) {
        crabe::shared::Logger::getInstance().debug("CrabeLoader DLL unloaded.");
    }
    return TRUE;
}

int main()
{
    DllMain(GetModuleHandle(nullptr), DLL_PROCESS_ATTACH, nullptr);
    crabe::shared::Logger::getInstance().info("CrabeLoader started.");

    return 0;
}
