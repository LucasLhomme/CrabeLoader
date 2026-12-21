/*
** CrabeLoader
** File description:
** Brings the loader up: adopts the game Lua state, installs hooks, and arms the keybinds.
** Engine-versioned fixes require a matching game profile; degraded mode skips them safely.
** Loads no mod file -- discovery and ordering live in src/application/loader/mod_manager.cpp.
**
** Authors: @LucasLhomme
*/

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#include <windows.h>

#include "application/loader/loader.hpp"
#include "application/scripting/lua_runtime.hpp"
#include "application/loader/mod_manager.hpp"
#include "application/plugins/plugin_api.hpp"
#include "application/updates/update_launcher.hpp"
#include "infrastructure/diagnostics/crash_handler.hpp"
#include "infrastructure/diagnostics/crash_reporter.hpp"
#include "infrastructure/engine/engine_asset_loader.hpp"
#include "infrastructure/engine/engine_free_camera.hpp"
#include "infrastructure/engine/engine_gateway.hpp"
#include "infrastructure/engine/engine_meridian.hpp"
#include "infrastructure/engine/engine_resolution.hpp"
#include "infrastructure/engine/engine_shaders.hpp"
#include "infrastructure/engine/engine_startup.hpp"
#include "infrastructure/runtime/http_redirect.hpp"
#include "infrastructure/scripting/lua_symbols.hpp"
#include "infrastructure/scripting/lua_call.hpp"
#include "infrastructure/patch/patch_borderless.hpp"
#include "infrastructure/patch/patch_keybind.hpp"
#include "infrastructure/patch/patch_resolution.hpp"
#include "infrastructure/patch/patch_bone_palette.hpp"
#include "infrastructure/patch/patch_purecall_watch.hpp"
#include "infrastructure/patch/patch_wwise_music.hpp"
#include "presentation/input/dinput_hook.hpp"
#include "presentation/input/input_hook.hpp"
#include "presentation/input/input_remap.hpp"
#include "infrastructure/hooking/message_hook.hpp"
#include "infrastructure/vfs/vfs_override_manager.hpp"
#include "infrastructure/vfs/vfs_hook.hpp"
#include "presentation/render/render_hook.hpp"
#include "domain/runtime/config.hpp"
#include "domain/game_profile.hpp"
#include "shared/keybind_names.hpp"
#include "shared/logger.hpp"

namespace crabe::application {

namespace {

    bool isExtendedKey(int virtualKey)
    {
        switch (virtualKey) {
            case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
            case VK_PRIOR: case VK_NEXT: case VK_END: case VK_HOME:
            case VK_INSERT: case VK_DELETE:
            case VK_DIVIDE: case VK_NUMLOCK:
                return true;
            default:
                return false;
        }
    }

    std::string virtualKeyName(int virtualKey)
    {
        LONG scanCode = MapVirtualKeyA(static_cast<UINT>(virtualKey), MAPVK_VK_TO_VSC);
        LONG lParam = scanCode << 16;
        if (isExtendedKey(virtualKey))
            lParam |= 1 << 24;

        char buffer[64];
        int len = GetKeyNameTextA(lParam, buffer, sizeof(buffer));
        if (len <= 0)
            return std::format("VK 0x{:X}", virtualKey);
        return std::string(buffer, len);
    }

    // Resolves a config-file key name to a virtual key, falling back on error.
    int resolveKeybind(const std::string& configuredName, int fallback, const char* which)
    {
        if (configuredName.empty())
            return fallback;

        if (const auto virtualKey = crabe::shared::parseVirtualKeyName(configuredName))
            return *virtualKey;

        crabe::shared::Logger::getInstance().warning(
            "Loader: crabe.toml [keybinds].{} = \"{}\" is not a recognised key name; keeping the default.",
            which, configuredName);
        return fallback;
    }

    // Sets logger level from configuration string.
    void applyConfiguredLogLevel(const std::string& configuredLevel)
    {
        std::string lower = configuredLevel;
        std::ranges::transform(lower, lower.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });

        crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
        if (lower == "debug") logger.setLogLevel(crabe::shared::LogLevel::DEBUG);
        else if (lower == "info") logger.setLogLevel(crabe::shared::LogLevel::INFO);
        else if (lower == "warning" || lower == "warn") logger.setLogLevel(crabe::shared::LogLevel::WARNING);
        else if (lower == "error") logger.setLogLevel(crabe::shared::LogLevel::ERR);
        else
            logger.warning("Loader: crabe.toml [general].logLevel = \"{}\" is not recognised "
                           "(expected debug, info, warning or error); leaving the level unchanged.",
                           configuredLevel);
    }

} // namespace

Loader& Loader::get()
{
    static Loader instance;
    return instance;
}

void Loader::onLuaState(void *L)
{
    if (!L) {
        crabe::shared::Logger::getInstance().error("Loader: Lua state UNINJECTED.");
        return;
    }

    if (_modsLoaded)
        return;

    std::lock_guard<std::mutex> lock(_stateMutex);
    if (_modsLoaded)
        return;

    _luaState = L;
    _modsLoaded = true;
    crabe::shared::Logger::getInstance().debug("Loader: Lua state INJECTED.");
}

bool Loader::isInjected()
{
    return _luaState != nullptr;
}

bool Loader::isGameState(void* L) const
{
    return L && _initializedStates.count(L) != 0;
}

void Loader::onLoadmods()
{
    crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
    std::filesystem::path modsFolder = std::filesystem::current_path() / "mods";

    if (!isInjected()) {
        logger.error("Loader: Lua state not injected, skipping mod loading.");
        return;
    }

    crabe::domain::ModManager::get().discoverAndLoadMods(_luaState, modsFolder);
}

void Loader::registerKeybind(int virtualKey, std::function<void()> onPress)
{
    std::lock_guard<std::mutex> lock(_keybindsMutex);
    _keybinds[virtualKey] = Keybind{ std::move(onPress), false };
    crabe::shared::Logger::getInstance().debug("Loader: registered keybind for virtual key 0x{:X}.", virtualKey);
}

// Replaces the captured key set. An empty list restores normal forwarding.
void Loader::setCapturedKeys(std::vector<int> virtualKeys)
{
    std::lock_guard<std::mutex> lock(_capturedKeysMutex);
    _capturedKeys.clear();
    for (int virtualKey : virtualKeys)
        _capturedKeys.insert(virtualKey);
}

bool Loader::isKeyCaptured(int virtualKey) const
{
    std::lock_guard<std::mutex> lock(_capturedKeysMutex);
    return _capturedKeys.count(virtualKey) != 0;
}

void Loader::registerLuaKeybind(int virtualKey, const std::string& luaFunctionName)
{
    registerKeybind(virtualKey, [this, luaFunctionName]() {
        queueLuaCall(luaFunctionName);
    });
}

void Loader::queueLuaCall(const std::string& luaFunctionName)
{
    std::lock_guard<std::mutex> lock(_luaCallQueueMutex);
    _pendingLuaCalls.push_back(luaFunctionName);
}

void Loader::drainPendingKeybindCalls(void* L)
{
    std::vector<std::string> pending;
    {
        std::lock_guard<std::mutex> lock(_luaCallQueueMutex);
        if (_pendingLuaCalls.empty())
            return;
        pending.swap(_pendingLuaCalls);
    }

    for (const auto& luaFunctionName : pending) {
        if (!crabe::infrastructure::LuaCall::get().runGlobalIfExists(L, luaFunctionName)) {
            crabe::shared::Logger::getInstance().warning("Loader: keybind call '{}()' raised a Lua error.", luaFunctionName);
        }
    }
}

void Loader::queueConsoleSnippet(const std::string& rawInput)
{
    std::string input = rawInput;

    size_t start = input.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
        return;
    input.erase(0, start);
    size_t end = input.find_last_not_of(" \t\r\n");
    if (end != std::string::npos)
        input.erase(end + 1);

    crabe::shared::Logger::getInstance().info("> {}", input);

    if (input.front() == '=')
        input = "return tostring(" + input.substr(1) + ")";

    crabe::infrastructure::CrashReporter::pushBreadcrumb("Loader: console snippet queued");

    std::lock_guard<std::mutex> lock(_snippetQueueMutex);
    _pendingSnippets.push_back(input);
}

void Loader::drainRemoteCommandFile(void* L)
{
    (void)L;

    constexpr auto kInterval = std::chrono::milliseconds(250);
    auto now = std::chrono::steady_clock::now();
    if (now - _lastRemoteCommandProbe < kInterval)
        return;
    _lastRemoteCommandProbe = now;

    static const std::filesystem::path kPath =
        std::filesystem::current_path() / "crabe_remote_cmd.txt";

    std::ifstream file(kPath);
    if (!file)
        return;

    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();

    std::error_code removeError;
    std::filesystem::remove(kPath, removeError);
    if (removeError) {
        crabe::shared::Logger::getInstance().warning("Loader: could not consume {} ({}); skipping it to avoid a crash loop.",
            kPath.filename().string(), removeError.message());
        return;
    }

    if (content.find_first_not_of(" \t\r\n") == std::string::npos)
        return;

    queueConsoleSnippet(content);
}

// Drives periodic game ticks, executes pending menus, and handles mod reload.
void Loader::runTicks(void* L)
{
    if (!_runtimeReady)
        return;

    if (crabe::domain::ModManager::get().needsReload(L)) {
        crabe::infrastructure::CrashReporter::pushBreadcrumb("Loader: hot reload requested");
        crabe::infrastructure::VfsOverrideManager::get().scanModsDirectory(std::filesystem::current_path() / "mods");
        crabe::domain::ModManager::get().reloadAllMods(L);
        crabe::infrastructure::patch::PatchResolution::apply(L);
        crabe::infrastructure::patch::PatchBorderless::apply(L);
        crabe::infrastructure::patch::PatchKeybind::apply(L);
    }

    constexpr auto kInterval = std::chrono::milliseconds(16);

    auto now = std::chrono::steady_clock::now();
    auto elapsed = now - _lastTick;
    if (elapsed < kInterval)
        return;

    _lastTick = now;
    double dt = std::chrono::duration<double>(elapsed).count();

    {
        const crabe::infrastructure::ScopedHook scopedHook("Loader::callTick");
        crabe::infrastructure::LuaCall::get().callTick(L, dt);
    }

    drainPendingKeyEvents(L);
    drainPendingKeybindCalls(L);
    drainRemoteCommandFile(L);
    drainPendingSnippets(L);
    drainPluginSnippets(L);
    drainPluginValueChanges(L);
    drainLuaOutput(L);
    drainQuarantineReport(L);

    {
        const crabe::infrastructure::ScopedHook scopedHook("PluginApi::dispatchFrame");
        crabe::application::PluginApi::get().dispatchFrame(dt);
    }

    crabe::infrastructure::CrashHandler::runGuarded([L]() {
        crabe::domain::ModManager::get().dispatchDraw(L);
    }, "Loader::dispatchDraw");
}

// Emits every key press collected by the window thread since the last tick.
void Loader::drainPendingKeyEvents(void* L)
{
    std::vector<PendingKeyEvent> pending;
    {
        std::lock_guard<std::mutex> lock(_keyEventQueueMutex);
        if (_pendingKeyEvents.empty())
            return;
        pending.swap(_pendingKeyEvents);
    }

    for (const PendingKeyEvent& event : pending) {
        crabe::infrastructure::LuaCall::get().runSnippet(L, std::format(
            "if Crabe and Crabe.Events and Crabe.Events.emit then Crabe.Events.emit('keyDown', {}, {}) end",
            event.virtualKey, event.isRepeat ? "true" : "false"));
    }
}

// Queues Lua from a native plugin; nothing runs until the next tick on the script thread.
void Loader::queuePluginSnippet(const std::string& owner, std::string code,
                                std::function<void(bool ok, const std::string& result)> onResult)
{
    std::lock_guard<std::mutex> lock(_pluginSnippetQueueMutex);
    _pendingPluginSnippets.push_back({owner, std::move(code), std::move(onResult)});
}

// Runs the Lua chunks plugins queued since the last tick, delivering results or logging failures.
void Loader::drainPluginSnippets(void* L)
{
    std::vector<PendingPluginSnippet> pending;
    {
        std::lock_guard<std::mutex> lock(_pluginSnippetQueueMutex);
        if (_pendingPluginSnippets.empty())
            return;
        pending.swap(_pendingPluginSnippets);
    }

    for (const PendingPluginSnippet& snippet : pending) {
        std::string result;
        const bool ok = crabe::infrastructure::LuaCall::get().runSnippet(L, snippet.code, result);
        if (!ok)
            crabe::shared::Logger::getInstance().error("PluginApi: Lua from {} failed: {}", snippet.owner, result);
        if (snippet.onResult)
            snippet.onResult(ok, result);
    }
}

// Registers a plugin Lua C function immediately when Lua is ready, or queues it until init completes.
bool Loader::registerPluginNative(const std::string& tableName, const std::string& fieldName,
                                  PluginLuaCFunction fn)
{
    if (tableName.empty() || fieldName.empty() || !fn)
        return false;
    if (_runtimeReady.load() && _luaState)
        return crabe::infrastructure::LuaCall::get().registerNativeFunction(
            _luaState, tableName.c_str(), fieldName.c_str(), fn);
    std::lock_guard<std::mutex> lock(_pluginNativeQueueMutex);
    _pendingPluginNatives.push_back({tableName, fieldName, fn});
    return true;
}

// Flushes queued plugin Lua C function registrations once the game Lua state is initialized.
void Loader::drainPendingPluginNatives(void* L)
{
    std::vector<PendingPluginNative> pending;
    {
        std::lock_guard<std::mutex> lock(_pluginNativeQueueMutex);
        if (_pendingPluginNatives.empty())
            return;
        pending.swap(_pendingPluginNatives);
    }
    for (const PendingPluginNative& item : pending) {
        if (!crabe::infrastructure::LuaCall::get().registerNativeFunction(
                L, item.tableName.c_str(), item.fieldName.c_str(), item.fn)) {
            crabe::shared::Logger::getInstance().error(
                "PluginApi: failed to register Lua native '{}.{}'.", item.tableName, item.fieldName);
        }
    }
}

// Emits a lifecycle event to native onEvent subscribers and (when ready) Lua Crabe.Events listeners.
void Loader::emitEvent(std::string_view eventName, std::string_view payload)
{
    PluginApi::get().dispatchEvent(eventName, payload);
    if (!_luaState)
        return;
    static constexpr std::string_view kChunk =
        "local e, p = ...; if Crabe and Crabe.Events then "
        "local fn = Crabe.Events._emitLocal or Crabe.Events.emit; "
        "if fn then fn(e, (p ~= '') and p or nil) end end";
    const std::string args[2] = {std::string(eventName), std::string(payload)};
    std::string err;
    if (!crabe::infrastructure::LuaCall::get().runChunkWithArgs(_luaState, kChunk, args, err)) {
        crabe::shared::Logger::getInstance().warning(
            "Loader: failed to emit Lua event '{}': {}", eventName, err);
    }
}

// Forwards shared value changes accumulated since the last tick to Lua Crabe.Plugins.watch handlers.
void Loader::drainPluginValueChanges(void* L)
{
    const auto changes = PluginApi::get().drainValueChanges();
    if (changes.empty())
        return;
    static constexpr std::string_view kChunk =
        "local k, hasVal, v = ...; if Crabe and Crabe.Plugins and Crabe.Plugins._notifyChanged then "
        "Crabe.Plugins._notifyChanged(k, (hasVal == '1') and v or nil) end";
    for (const auto& [key, val] : changes) {
        const std::string args[3] = {key, val ? "1" : "0", val.value_or("")};
        std::string err;
        if (!crabe::infrastructure::LuaCall::get().runChunkWithArgs(L, kChunk, args, err)) {
            crabe::shared::Logger::getInstance().warning(
                "Loader: failed to notify Lua watcher for '{}': {}", key, err);
        }
    }
}

void Loader::drainPendingSnippets(void* L)
{
    std::vector<std::string> pending;
    {
        std::lock_guard<std::mutex> lock(_snippetQueueMutex);
        if (_pendingSnippets.empty())
            return;
        pending.swap(_pendingSnippets);
    }

    for (const auto& code : pending) {
        std::string result;
        bool ok = crabe::infrastructure::LuaCall::get().runSnippet(L, code, result);

        if (!ok) {
            crabe::shared::Logger::getInstance().error("! {}", result);
        } else {
            crabe::shared::Logger::getInstance().info("= {}", result.empty() ? "(empty string)" : result);
        }
    }

    _lastOutputDrain = {};
    drainLuaOutput(L);
}

// Prepares a newly detected game Lua state: injects the API and natives, then initializes the built-in settings.
// The settings Lua is injected before the natives exist, so it can only initialize after they are registered.
void Loader::ensureRuntimeReady(void* L)
{
    if (!L)
        return;

    if (isGameState(L)) {
        if (crabe::infrastructure::LuaCall::get().hasGlobal(L, "Crabe"))
            return;
        _initializedStates.erase(L);
        crabe::shared::Logger::getInstance().info(
            "Loader: Lua state 0x{:X} lost the API -- the game reused a closed state's address; injecting again.",
            reinterpret_cast<uintptr_t>(L));
    } else if (_rejectedStates.count(L) != 0) {
        if (!crabe::infrastructure::LuaCall::get().hasGlobal(L, "UI_GetSparks"))
            return;
        _rejectedStates.erase(L);
    }
    constexpr auto kInterval = std::chrono::milliseconds(250);

    auto now = std::chrono::steady_clock::now();
    if (now - _lastReadyProbe < kInterval)
        return;
    _lastReadyProbe = now;

    crabe::lua_runtime::StateKind kind = crabe::lua_runtime::classifyState(L);
    if (kind != crabe::lua_runtime::StateKind::Game) {
        if (kind == crabe::lua_runtime::StateKind::NotTheGame) {
            _rejectedStates.insert(L);

            if (!_sawForeignState) {
                _sawForeignState = true;
                crabe::shared::Logger::getInstance().debug(
                    "Loader: skipping a Lua state without the game's natives (shader compiler); still waiting.");
            }
        }
        return;
    }

    _initializedStates.insert(L);
    _luaState = L;

    setCapturedKeys({});
    crabe::presentation::InputHook::get().setCaptured(false);
    crabe::presentation::InputRemap::get().clearAll();

    crabe::shared::Logger::getInstance().info("Loader: game Lua state 0x{:X} ready, injecting the API ({} state(s) so far).",
                            reinterpret_cast<uintptr_t>(L), _initializedStates.size());

    crabe::lua_runtime::injectAll(L);
    crabe::lua_runtime::registerNatives(L);
    drainPendingPluginNatives(L);

    crabe::infrastructure::patch::PatchResolution::apply(L);
    crabe::infrastructure::patch::PatchBorderless::apply(L);
    crabe::infrastructure::patch::PatchKeybind::apply(L);

    if (!crabe::infrastructure::LuaCall::get().runSnippet(L,
            "assert(Crabe.Settings._initBuiltins(), 'native settings callbacks are not registered')")) {
        crabe::shared::Logger::getInstance().error("Loader: failed to initialize built-in settings.");
    }
    if (!_characterInjectionScript.empty()) {
        crabe::shared::Logger::getInstance().info("Loader: injecting character definitions into Lua state ({} bytes).",
                                                  _characterInjectionScript.size());
        crabe::infrastructure::LuaCall::get().runSnippet(L, _characterInjectionScript);
    }

    onLoadmods();
    _runtimeReady = true;
    emitEvent("lua_ready", "");
}

void Loader::drainLuaOutput(void* L)
{
    constexpr auto kInterval = std::chrono::milliseconds(100);

    auto now = std::chrono::steady_clock::now();
    if (now - _lastOutputDrain < kInterval)
        return;
    _lastOutputDrain = now;

    std::string output;
    if (!crabe::infrastructure::LuaCall::get().runSnippet(L, "return Crabe and Crabe.flush() or ''", output))
        return;

    size_t start = 0;
    while (start < output.size()) {
        size_t end = output.find('\n', start);
        if (end == std::string::npos)
            end = output.size();

        if (end > start) crabe::shared::Logger::getInstance().debug("{}", output.substr(start, end - start));
        start = end + 1;
    }
}

// Polls quarantine report at a fixed interval on the script thread.
void Loader::drainQuarantineReport(void* L)
{
    constexpr auto kInterval = std::chrono::milliseconds(1000);

    auto now = std::chrono::steady_clock::now();
    if (now - _lastQuarantinePoll < kInterval)
        return;
    _lastQuarantinePoll = now;

    std::string report;
    if (!crabe::infrastructure::LuaCall::get().runSnippet(
            L, "return Crabe.Quarantine and Crabe.Quarantine.report() or ''", report))
        return;

    static const std::filesystem::path kGameRoot = std::filesystem::current_path();

    crabe::domain::QuarantineSnapshot snapshot = crabe::domain::QuarantineSnapshot::parseReport(report);
    crabe::domain::Config::active().updateQuarantineSnapshot(kGameRoot, snapshot);
}

// Binds default keybinds from configuration.
void Loader::registerDefaultKeybinds()
{
    const crabe::domain::Config& config = crabe::domain::Config::active();

    const int hotReloadKey = resolveKeybind(config.hotReloadKeybind(), VK_F4, "hotReload");
    registerKeybind(hotReloadKey, []() {
        crabe::domain::ModManager::get().requestHotReload();
    });

    const int devOverlayKey = resolveKeybind(config.devOverlayKeybind(), VK_INSERT, "devOverlay");
    registerKeybind(devOverlayKey, []() {
        crabe::presentation::RenderHook::get().toggleMenu();
    });
}

// Updates keybind states and executes callbacks on key-down transitions.
void Loader::onKeyEvent(int virtualKey, bool isDown, bool isRepeat)
{
    std::function<void()> callback;
    {
        std::lock_guard<std::mutex> lock(_keybindsMutex);
        auto it = _keybinds.find(virtualKey);
        if (it != _keybinds.end()) {
            if (isDown && !it->second.wasDown)
                callback = it->second.onPress;
            it->second.wasDown = isDown;
        }
    }

    if (callback) {
        crabe::shared::Logger::getInstance().debug("Loader: keybind pressed: {} (virtual key 0x{:X}).",
                                    virtualKeyName(virtualKey), virtualKey);
        callback();
    }

    if (isDown && _runtimeReady) {
        std::lock_guard<std::mutex> lock(_keyEventQueueMutex);
        if (_pendingKeyEvents.size() < kMaxPendingKeyEvents)
            _pendingKeyEvents.push_back({ virtualKey, isRepeat });
    }
}

// Configures HTTP redirect rules and hooks WinHTTP if rules exist.
static void installHttpRedirects(const crabe::domain::Config& config)
{
    auto& logger = crabe::shared::Logger::getInstance();
    crabe::infrastructure::HttpRedirectRules rules;
    for (const auto& [host, url] : config.httpRedirects()) {
        if (auto added = rules.add(host, url); !added)
            logger.error("Loader: crabe.toml [http.redirect] \"{}\": {}; rule ignored.", host, added.error());
        else
            logger.info("Loader: crabe.toml [http.redirect] {} -> {}", host, url);
    }
    if (!rules.empty() && !crabe::infrastructure::HttpRedirect::get().initialize(std::move(rules)))
        logger.error("Loader: [http.redirect] is configured but WinHTTP could not be hooked.");
}

// Tracks started loader subsystems and tears them down in exact reverse startup order.
class SubsystemRegistry final {
public:
    using ShutdownFn = void (*)();

    void registerShutdown(ShutdownFn shutdownFunction)
    {
        _shutdownOrder.push_back(shutdownFunction);
    }

    void shutdownAll() noexcept
    {
        while (!_shutdownOrder.empty()) {
            const ShutdownFn shutdownFunction = _shutdownOrder.back();
            _shutdownOrder.pop_back();
            if (shutdownFunction)
                shutdownFunction();
        }
    }

private:
    std::vector<ShutdownFn> _shutdownOrder;
};

SubsystemRegistry& subsystemRegistry()
{
    static SubsystemRegistry registry;
    return registry;
}

void logConfigDiagnostics(const crabe::domain::Config& config, crabe::shared::Logger& logger)
{
    if (const auto& diagnostic = config.diagnostic()) {
        logger.error("Loader: {}; using defaults. The file on disk was left untouched.",
                     diagnostic->what());
    }
    for (const std::string& ignoredKey : config.getIgnoredKeys())
        logger.debug("Loader: crabe.toml: key '{}' is not recognised and was ignored.", ignoredKey);
    if (!config.activeProfileFound()) {
        logger.warning("Loader: crabe.toml: [general].profile = \"{}\" names no [profiles.{}] table; "
                       "loading every mod.", config.activeProfileName(), config.activeProfileName());
    }
}

void logRefusedDecision(const crabe::lua_symbols::Resolution& resolution,
                        crabe::shared::Logger& logger)
{
    const crabe::domain::PeIdentity identity = crabe::domain::runningGameIdentity();

    logger.error("========================================================================");
    logger.error("Loader: REFUSING TO MODIFY THIS GAME.");
    logger.error("Loader: no profile matches this executable "
                 "(TimeDateStamp 0x{:08X}, SizeOfImage 0x{:X}, CheckSum 0x{:08X}),",
                 identity.timeDateStamp, identity.sizeOfImage, identity.checkSum);
    logger.error("Loader: and {}/{} Lua symbols could not be found by scanning either.",
                 resolution.total - resolution.resolved, resolution.total);
    logger.error("Loader: nothing has been hooked and no byte has been patched. The game "
                 "will start, unmodded.");
    logger.error("Loader: add a profile for TimeDateStamp 0x{:08X} to "
                 "src/domain/game_profile.cpp to support this build.",
                 identity.timeDateStamp);
    logger.error("========================================================================");
}

void logDegradedDecision(const crabe::lua_symbols::Resolution& resolution,
                         crabe::shared::Logger& logger)
{
    const crabe::domain::PeIdentity identity = crabe::domain::runningGameIdentity();

    logger.warning("========================================================================");
    logger.warning("Loader: DEGRADED MODE -- unrecognised game build.");
    logger.warning("Loader: no profile matches this executable "
                   "(TimeDateStamp 0x{:08X}, SizeOfImage 0x{:X}).",
                   identity.timeDateStamp, identity.sizeOfImage);
    logger.warning("Loader: all {} Lua symbols were found by scanning, so mods will load, "
                   "but no address was confirmed against a measured RVA.", resolution.total);
    logger.warning("========================================================================");
}

void installConfiguredPatches(const crabe::domain::Config& config,
                              crabe::domain::LoadDecision decision,
                              crabe::shared::Logger& logger,
                              SubsystemRegistry& registry)
{
    if (!config.fixMusicStreams()) {
        logger.info("Loader: Wwise music stream fix disabled by crabe.toml ([audio].fix_music_streams = false).");
    } else if (decision != crabe::domain::LoadDecision::Supported) {
        logger.warning("Loader: Wwise music stream fix skipped ({}); requires a measured game profile.",
                       crabe::domain::describe(decision));
    } else {
        crabe::infrastructure::patch::PatchWwiseMusic::get().install();
    }
    registry.registerShutdown([]() {
        crabe::infrastructure::patch::PatchWwiseMusic::get().remove();
    });

    if (!config.fixBonePalette()) {
        logger.info("Loader: bone palette widening disabled by crabe.toml ([render].fix_bone_palette = false).");
    } else {
        crabe::infrastructure::patch::PatchBonePalette::get().install();
    }
    registry.registerShutdown([]() {
        crabe::infrastructure::patch::PatchBonePalette::get().remove();
    });

    if (!config.watchPureCall()) {
        logger.info("Loader: CRT _purecall watcher disabled by crabe.toml ([fixes].watch_purecall = false).");
    } else if (decision != crabe::domain::LoadDecision::Supported) {
        logger.warning("Loader: CRT _purecall watcher skipped ({}); requires a measured game profile.",
                       crabe::domain::describe(decision));
    } else {
        crabe::infrastructure::patch::PatchPureCallWatch::get().install();
    }
    registry.registerShutdown([]() {
        crabe::infrastructure::patch::PatchPureCallWatch::get().remove();
    });
}

void initializeRuntimeSubsystems(const crabe::domain::Config& config,
                                 crabe::domain::LoadDecision decision,
                                 crabe::shared::Logger& logger,
                                 SubsystemRegistry& registry)
{
    if (!crabe::presentation::RenderHook::get().initialize())
        logger.warning("Loader: failed to initialize the render hook (overlay disabled).");
    registry.registerShutdown([]() { crabe::presentation::RenderHook::get().uninitialize(); });

    crabe::infrastructure::MessageHook::get().initialize();
    registry.registerShutdown([]() { crabe::infrastructure::MessageHook::get().uninitialize(); });

    registry.registerShutdown([]() { crabe::infrastructure::EngineResolution::get().uninitialize(); });

    crabe::infrastructure::EngineShaders::get().initialize();
    registry.registerShutdown([]() { crabe::infrastructure::EngineShaders::get().uninitialize(); });

    crabe::infrastructure::EngineMeridian::get().initialize();
    registry.registerShutdown([]() { crabe::infrastructure::EngineMeridian::get().uninitialize(); });

    crabe::infrastructure::EngineGateway::get().initialize();
    registry.registerShutdown([]() { crabe::infrastructure::EngineGateway::get().uninitialize(); });

    crabe::infrastructure::EngineFreeCamera::get().initialize();
    registry.registerShutdown([]() { crabe::infrastructure::EngineFreeCamera::get().uninitialize(); });

    crabe::presentation::DirectInputHook::get().initialize();
    registry.registerShutdown([]() { crabe::presentation::DirectInputHook::get().uninitialize(); });

    crabe::presentation::InputHook::get().initialize();
    registry.registerShutdown([]() { crabe::presentation::InputHook::get().uninitialize(); });

    if (!crabe::infrastructure::VfsOverrideManager::get().isInitialized())
        crabe::infrastructure::VfsOverrideManager::get().initialize(std::filesystem::current_path());
    registry.registerShutdown([]() { crabe::infrastructure::VfsOverrideManager::get().clear(); });

    if (!crabe::infrastructure::VfsHook::get().isHooked())
        crabe::infrastructure::VfsHook::get().initialize(config.looseOverPacked());
    registry.registerShutdown([]() { crabe::infrastructure::VfsHook::get().uninitialize(); });

    crabe::infrastructure::EngineAssetLoader::get().initialize();
    registry.registerShutdown([]() { crabe::infrastructure::EngineAssetLoader::get().uninitialize(); });

    installConfiguredPatches(config, decision, logger, registry);

    // HTTP redirects and plugins must tear down before the patches and hooks they depend on.
    registry.registerShutdown([]() { crabe::infrastructure::HttpRedirect::get().uninitialize(); });
    registry.registerShutdown([]() { crabe::application::PluginApi::get().shutdownPlugins(); });
}

bool Loader::initialize()
{
    crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();

    crabe::domain::Config::initializeActive(std::filesystem::current_path());
    const crabe::domain::Config& config = crabe::domain::Config::active();
    logConfigDiagnostics(config, logger);
    applyConfiguredLogLevel(config.logLevel());

    crabe::application::startUpdateCheckInBackground(config.updateCheckEnabled());

    const auto moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandle(nullptr));
    const crabe::domain::GameProfile* profile = crabe::domain::activeProfile();

    loadOverridesFromDisk();
    loadCharactersFromDisk();
    const crabe::lua_symbols::Resolution resolution = crabe::lua_symbols::resolveAll(moduleBase, profile);
    const crabe::domain::LoadDecision decision =
        crabe::domain::decideLoad(profile != nullptr, resolution.allResolved());

    if (decision == crabe::domain::LoadDecision::Refuse) {
        logRefusedDecision(resolution, logger);
        return false;
    }

    installHttpRedirects(config);

    if (decision == crabe::domain::LoadDecision::Degraded)
        logDegradedDecision(resolution, logger);

    if (!crabe::infrastructure::LuaCall::get().initialize(resolution.addresses)) {
        logger.error("Loader: failed to initialize LuaCall.");
        return false;
    }

    SubsystemRegistry& registry = subsystemRegistry();
    registry.registerShutdown([]() { crabe::infrastructure::LuaCall::get().uninitialize(); });

    if (profile)
        logger.info("Loader: initialized against profile '{}'.", profile->id);
    else
        logger.info("Loader: initialized (degraded, no profile).");
    registerDefaultKeybinds();

    if (config.skipStartupLogos() && !crabe::infrastructure::EngineStartup::get().skipLogos())
        logger.warning("Loader: skipLogos is set in crabe.toml but the startup logos could not be skipped.");

    initializeRuntimeSubsystems(config, decision, logger, registry);
    return true;
}

void Loader::uninitialize()
{
    subsystemRegistry().shutdownAll();
}

} // namespace crabe::application

