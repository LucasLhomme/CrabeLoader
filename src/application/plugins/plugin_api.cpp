/*
** CrabeLoader
** File description:
** Builds one CrabePluginApi table per plugin and implements its functions as C callbacks.
** A callback finds its plugin from the table pointer, so one set of functions serves every plugin.
** No callback lets a C++ exception escape; CrabePluginInit and render callbacks run under SEH.
**
** Authors: @LucasLhomme, @lightningcal
*/

#include "application/plugins/plugin_api.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>

#include "shared/version.hpp"

namespace crabe::application {

    struct PluginApi::Entry {
        CrabePluginApi table{};
        PluginApi* api{nullptr};
        void* module{nullptr};
        std::string name;
        std::string owner;
        CrabePluginShutdownFn shutdown{nullptr};
        std::atomic<bool> shutdownDone{false};
        CrabePresentFn present{nullptr};
        void* presentUser{nullptr};
        CrabeResizeFn resize{nullptr};
        void* resizeUser{nullptr};
        CrabeFrameFn frame{nullptr};
        void* frameUser{nullptr};
        std::atomic<bool> presentOff{false};
        std::atomic<bool> resizeOff{false};
        std::atomic<bool> frameOff{false};
    };

    struct PluginApi::RenderCallbacks {
        struct Present {
            PluginApi::Entry* entry;
            CrabePresentFn callback;
            void* user;
        };
        struct Resize {
            PluginApi::Entry* entry;
            CrabeResizeFn callback;
            void* user;
        };
        std::vector<Present> present;
        std::vector<Resize> resize;
    };

    struct PluginApi::FrameCallbacks {
        struct Slot {
            PluginApi::Entry* entry;
            CrabeFrameFn callback;
            void* user;
        };
        std::vector<Slot> slots;
    };

    struct PluginApi::EventSub {
        PluginApi::Entry* entry{nullptr};
        std::string eventName;
        CrabeEventFn callback{nullptr};
        void* user{nullptr};
        std::atomic<bool> disabled{false};
    };

    struct PluginApi::ValueWatcher {
        PluginApi::Entry* entry{nullptr};
        std::string prefix;
        CrabeValueChangedFn callback{nullptr};
        void* user{nullptr};
        std::atomic<bool> disabled{false};
    };

    struct PluginApiAccess {
        /// Returns the host of the instance an entry belongs to.
        static PluginHost& host(const PluginApi::Entry& entry) { return entry.api->_host; }

        /// Stores a plugin's Present callback and republishes the list the render thread reads.
        static void setPresent(PluginApi::Entry& entry, CrabePresentFn callback, void* user)
        {
            const std::lock_guard lock(entry.api->_mutex);
            if (entry.present == callback && entry.presentUser == user)
                return;
            entry.present = callback;
            entry.presentUser = user;
            entry.api->publishRenderCallbacks();
        }

        /// Stores a plugin's ResizeBuffers callback and republishes the list the render thread reads.
        static void setResize(PluginApi::Entry& entry, CrabeResizeFn callback, void* user)
        {
            const std::lock_guard lock(entry.api->_mutex);
            if (entry.resize == callback && entry.resizeUser == user)
                return;
            entry.resize = callback;
            entry.resizeUser = user;
            entry.api->publishRenderCallbacks();
        }

        /// Stores a plugin's per-frame callback and republishes the frame callback snapshot.
        static void setFrame(PluginApi::Entry& entry, CrabeFrameFn callback, void* user)
        {
            const std::lock_guard lock(entry.api->_mutex);
            if (entry.frame == callback && entry.frameUser == user)
                return;
            entry.frame = callback;
            entry.frameUser = user;
            entry.api->publishFrameCallbacks();
        }

        /// Adds, replaces, or removes a plugin's subscription for `eventName`.
        static void setEventSub(PluginApi::Entry& entry, std::string_view eventName,
                                CrabeEventFn callback, void* user)
        {
            const std::lock_guard lock(entry.api->_mutex);
            auto& subs = entry.api->_eventSubs;
            auto it = std::ranges::find_if(subs, [&](const std::unique_ptr<PluginApi::EventSub>& sub) {
                return sub->entry == &entry && sub->eventName == eventName;
            });
            if (!callback) {
                if (it != subs.end())
                    subs.erase(it);
                return;
            }
            if (it != subs.end()) {
                (*it)->callback = callback;
                (*it)->user = user;
                (*it)->disabled.store(false, std::memory_order_relaxed);
                return;
            }
            auto sub = std::make_unique<PluginApi::EventSub>();
            sub->entry = &entry;
            sub->eventName = std::string(eventName);
            sub->callback = callback;
            sub->user = user;
            subs.push_back(std::move(sub));
        }

        /// Adds, replaces, or removes a plugin's shared value watcher for `prefix`.
        static void setValueWatcher(PluginApi::Entry& entry, std::string_view prefix,
                                    CrabeValueChangedFn callback, void* user)
        {
            const std::lock_guard lock(entry.api->_mutex);
            auto& watchers = entry.api->_valueWatchers;
            auto it = std::ranges::find_if(watchers, [&](const std::unique_ptr<PluginApi::ValueWatcher>& w) {
                return w->entry == &entry && w->prefix == prefix;
            });
            if (!callback) {
                if (it != watchers.end())
                    watchers.erase(it);
                return;
            }
            if (it != watchers.end()) {
                (*it)->callback = callback;
                (*it)->user = user;
                (*it)->disabled.store(false, std::memory_order_relaxed);
                return;
            }
            auto watcher = std::make_unique<PluginApi::ValueWatcher>();
            watcher->entry = &entry;
            watcher->prefix = std::string(prefix);
            watcher->callback = callback;
            watcher->user = user;
            watchers.push_back(std::move(watcher));
        }

        /// Returns cached environment info strings with stable addresses for the lifetime of PluginApi.
        static const PluginEnvInfo& cachedEnv(PluginApi& api)
        {
            const std::lock_guard lock(api._mutex);
            if (!api._cachedEnv)
                api._cachedEnv = api._host.envInfo();
            return *api._cachedEnv;
        }
    };

    namespace {

        /// Returns monotonic milliseconds since an arbitrary epoch.
        std::int64_t steadyNowMs() noexcept
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now().time_since_epoch())
                .count();
        }

        /// Copies a UTF-8 string into a caller buffer (always NUL-terminated when bufferSize > 0)
        /// and returns the full length in bytes.
        int copyStringOut(const std::string& src, char* buffer, uint32_t bufferSize) noexcept
        {
            if (buffer && bufferSize > 0) {
                const std::size_t copied = std::min<std::size_t>(src.size(), bufferSize - 1);
                std::memcpy(buffer, src.data(), copied);
                buffer[copied] = '\0';
            }
            return static_cast<int>(src.size());
        }

        struct TableIndex {
            std::mutex mutex;
            std::map<const CrabePluginApi*, PluginApi::Entry*> entries;
        };

        /// Maps every table handed out to its plugin. Never destroyed: a plugin may still call in while the
        /// process exits, after this DLL's statics would otherwise be gone.
        TableIndex& tables()
        {
            static TableIndex* index = std::make_unique<TableIndex>().release();
            return *index;
        }

        /// Returns the plugin a table belongs to, or null for a pointer CrabeLoader never handed out.
        PluginApi::Entry* entryOf(const CrabePluginApi* self)
        {
            TableIndex& index = tables();
            const std::lock_guard lock(index.mutex);
            const auto it = index.entries.find(self);
            return it == index.entries.end() ? nullptr : it->second;
        }

        /// Calls a plugin's Present callback under SEH; returns the exception code it raised, or 0.
        DWORD callPresentGuarded(CrabePresentFn callback, void* swapChain, uint32_t flags, void* user) noexcept
        {
            __try {
                callback(swapChain, flags, user);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return GetExceptionCode();
            }
            return 0;
        }

        /// Calls a plugin's ResizeBuffers callback under SEH; returns the exception code it raised, or 0.
        DWORD callResizeGuarded(CrabeResizeFn callback, void* swapChain, void* user) noexcept
        {
            __try {
                callback(swapChain, user);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return GetExceptionCode();
            }
            return 0;
        }

        /// Calls a plugin's CrabePluginInit under SEH; returns the exception code it raised, or 0.
        DWORD callInitGuarded(CrabePluginInitFn init, const CrabePluginApi* table) noexcept
        {
            __try {
                init(table);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return GetExceptionCode();
            }
            return 0;
        }

        /// Calls a plugin's CrabePluginShutdown under SEH; returns the exception code it raised, or 0.
        DWORD callShutdownGuarded(CrabePluginShutdownFn shutdown, const CrabePluginApi* table) noexcept
        {
            __try {
                shutdown(table);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return GetExceptionCode();
            }
            return 0;
        }

        /// Calls a plugin's onFrame callback under SEH; returns the exception code it raised, or 0.
        DWORD callFrameGuarded(CrabeFrameFn callback, double dt, void* user) noexcept
        {
            __try {
                callback(dt, user);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return GetExceptionCode();
            }
            return 0;
        }

        /// Calls a plugin's onEvent callback under SEH; returns the exception code it raised, or 0.
        DWORD callEventGuarded(CrabeEventFn callback, const char* eventName, const char* payload,
                               void* user) noexcept
        {
            __try {
                callback(eventName, payload, user);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return GetExceptionCode();
            }
            return 0;
        }

        /// Calls a plugin's onValueChanged callback under SEH; returns the exception code it raised, or 0.
        DWORD callValueChangedGuarded(CrabeValueChangedFn callback, const char* key, const char* value,
                                      void* user) noexcept
        {
            __try {
                callback(key, value, user);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return GetExceptionCode();
            }
            return 0;
        }

        /// Calls a plugin's runLuaEx result callback under SEH; returns the exception code it raised, or 0.
        DWORD callLuaResultGuarded(CrabeLuaResultFn callback, int ok, const char* result, void* user) noexcept
        {
            __try {
                callback(ok, result, user);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return GetExceptionCode();
            }
            return 0;
        }

        /// CrabePluginApi::log.
        void __cdecl apiLog(const CrabePluginApi* self, int level, const char* message)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !message)
                    return;
                const int clamped = std::clamp(level, static_cast<int>(CRABE_LOG_DEBUG), static_cast<int>(CRABE_LOG_ERROR));
                PluginApiAccess::host(*entry).log(clamped, std::format("[{}] {}", entry->name, message));
            } catch (...) {
            }
        }

        /// CrabePluginApi::installHook.
        int __cdecl apiInstallHook(const CrabePluginApi* self, void* target, void* detour, void** original,
                                   const char* name)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !target || !detour)
                    return 0;
                const std::string hookName = std::format("{}:{}", entry->name, name ? name : "hook");
                if (!PluginApiAccess::host(*entry).installHook(entry->owner, hookName, target, detour, original)) {
                    PluginApiAccess::host(*entry).log(
                        CRABE_LOG_ERROR,
                        std::format("[{}] installHook('{}', 0x{:08X}) refused; see loader.log for owner or "
                                    "reservation details.",
                                    entry->name, name ? name : "hook",
                                    reinterpret_cast<std::uintptr_t>(target)));
                    return 0;
                }
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::removeHooks.
        int __cdecl apiRemoveHooks(const CrabePluginApi* self)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                return entry ? static_cast<int>(PluginApiAccess::host(*entry).removeHooks(entry->owner)) : 0;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::runLua.
        int __cdecl apiRunLua(const CrabePluginApi* self, const char* code)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !code || std::strspn(code, " \t\r\n") == std::strlen(code))
                    return 0;
                PluginApiAccess::host(*entry).queueLua(entry->name, code);
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::setValue.
        int __cdecl apiSetValue(const CrabePluginApi* self, const char* key, const char* value)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !key || !*key)
                    return 0;
                entry->api->setValue(key, value ? std::optional<std::string>(value) : std::nullopt);
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::getValue.
        int __cdecl apiGetValue(const CrabePluginApi* self, const char* key, char* buffer, uint32_t bufferSize)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !key)
                    return -1;
                const std::optional<std::string> found = entry->api->value(key);
                if (!found)
                    return -1;
                return copyStringOut(*found, buffer, bufferSize);
            } catch (...) {
                return -1;
            }
        }

        /// CrabePluginApi::onPresent.
        int __cdecl apiOnPresent(const CrabePluginApi* self, CrabePresentFn callback, void* user)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry)
                    return 0;
                PluginApiAccess::setPresent(*entry, callback, user);
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::onBeforeResize.
        int __cdecl apiOnBeforeResize(const CrabePluginApi* self, CrabeResizeFn callback, void* user)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry)
                    return 0;
                PluginApiAccess::setResize(*entry, callback, user);
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::guardedCall.
        int __cdecl apiGuardedCall(const CrabePluginApi* self, CrabeGuardedFn fn, void* user,
                                   const char* label, CrabeFaultInfo* outFault)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !fn)
                    return 0;
                if (outFault) {
                    outFault->code = 0;
                    outFault->address = nullptr;
                }
                const std::string context = std::format("{}:{}", entry->name, label && *label ? label : "guardedCall");
                const bool ok = PluginApiAccess::host(*entry).runGuarded(
                    [fn, user]() { fn(user); }, context.c_str(), outFault);
                return ok ? 1 : 0;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::breadcrumb.
        int __cdecl apiBreadcrumb(const CrabePluginApi* self, const char* message)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !message)
                    return 0;
                PluginApiAccess::host(*entry).pushBreadcrumb(std::format("[{}] {}", entry->name, message));
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::onFrame.
        int __cdecl apiOnFrame(const CrabePluginApi* self, CrabeFrameFn callback, void* user)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry)
                    return 0;
                PluginApiAccess::setFrame(*entry, callback, user);
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::onEvent.
        int __cdecl apiOnEvent(const CrabePluginApi* self, const char* eventName,
                               CrabeEventFn callback, void* user)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !eventName || !*eventName)
                    return 0;
                PluginApiAccess::setEventSub(*entry, eventName, callback, user);
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::takeValue.
        int __cdecl apiTakeValue(const CrabePluginApi* self, const char* key, char* buffer, uint32_t bufferSize)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !key)
                    return -1;
                const std::optional<std::string> found = entry->api->takeValue(key);
                if (!found)
                    return -1;
                return copyStringOut(*found, buffer, bufferSize);
            } catch (...) {
                return -1;
            }
        }

        /// CrabePluginApi::onValueChanged.
        int __cdecl apiOnValueChanged(const CrabePluginApi* self, const char* keyPrefix,
                                      CrabeValueChangedFn callback, void* user)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry)
                    return 0;
                PluginApiAccess::setValueWatcher(*entry, keyPrefix ? keyPrefix : "", callback, user);
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::runLuaEx.
        int __cdecl apiRunLuaEx(const CrabePluginApi* self, const char* code,
                                CrabeLuaResultFn onResult, void* user)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !code || std::strspn(code, " \t\r\n") == std::strlen(code))
                    return 0;
                if (!onResult) {
                    PluginApiAccess::host(*entry).queueLua(entry->name, code);
                    return 1;
                }
                PluginApi::Entry* targetEntry = entry;
                PluginApiAccess::host(*entry).queueLuaEx(
                    entry->name, code,
                    [targetEntry, onResult, user](bool ok, const std::string& result) {
                        const DWORD exception =
                            callLuaResultGuarded(onResult, ok ? 1 : 0, result.c_str(), user);
                        if (exception != 0) {
                            try {
                                PluginApiAccess::host(*targetEntry).log(
                                    CRABE_LOG_ERROR,
                                    std::format("PluginApi: {} raised exception 0x{:08X} in its runLuaEx callback.",
                                                targetEntry->name, exception));
                            } catch (...) {
                            }
                        }
                    });
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::registerLuaNative.
        int __cdecl apiRegisterLuaNative(const CrabePluginApi* self, const char* tableName,
                                         const char* fieldName, CrabeLuaCFunction fn)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !tableName || !*tableName || !fieldName || !*fieldName || !fn)
                    return 0;
                return PluginApiAccess::host(*entry).registerLuaNative(tableName, fieldName, fn) ? 1 : 0;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::getEnvInfo.
        int __cdecl apiGetEnvInfo(const CrabePluginApi* self, CrabeEnvInfo* outInfo)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !outInfo || outInfo->size < sizeof(uint32_t))
                    return 0;
                const PluginEnvInfo& info = PluginApiAccess::cachedEnv(*entry->api);
                const uint32_t callerSize = outInfo->size;
                CrabeEnvInfo filled{};
                filled.size = std::min<uint32_t>(callerSize, static_cast<uint32_t>(sizeof(CrabeEnvInfo)));
                filled.exeTimeDateStamp = info.exeTimeDateStamp;
                filled.exeSizeOfImage = info.exeSizeOfImage;
                filled.exeCheckSum = info.exeCheckSum;
                filled.gameRoot = info.gameRoot.c_str();
                filled.profileId = info.profileId.c_str();
                filled.profileName = info.profileName.c_str();
                std::memcpy(outInfo, &filled, filled.size);
                return 1;
            } catch (...) {
                return 0;
            }
        }

        /// CrabePluginApi::getConfigValue.
        int __cdecl apiGetConfigValue(const CrabePluginApi* self, const char* key,
                                      char* buffer, uint32_t bufferSize)
        {
            try {
                PluginApi::Entry* entry = entryOf(self);
                if (!entry || !key || !*key)
                    return -1;
                const std::optional<std::string> found = PluginApiAccess::host(*entry).configValue(key);
                if (!found)
                    return -1;
                return copyStringOut(*found, buffer, bufferSize);
            } catch (...) {
                return -1;
            }
        }

        /// Returns a path's file name as UTF-8, which never throws whatever the name holds.
        std::string utf8FileName(const std::filesystem::path& path)
        {
            const std::u8string text = path.filename().u8string();
            return std::string(text.begin(), text.end());
        }

    } // namespace

    std::string pluginOwnerId(std::string_view pluginName)
    {
        return std::format("plugin:{}", pluginName);
    }

    PluginApi::PluginApi(PluginHost& host) : _host(host)
    {
    }

    PluginApi::~PluginApi()
    {
        TableIndex& index = tables();
        const std::lock_guard lock(index.mutex);
        for (const std::unique_ptr<Entry>& entry : _entries)
            index.entries.erase(&entry->table);
    }

    std::size_t PluginApi::startPlugins(const std::vector<crabe::infrastructure::AsiLoadRecord>& records)
    {
        std::size_t started = 0;
        for (const crabe::infrastructure::AsiLoadRecord& record : records) {
            if (!record.module)
                continue;
            {
                const std::lock_guard lock(_mutex);
                if (std::ranges::any_of(_entries, [&](const auto& entry) { return entry->module == record.module; }))
                    continue;
            }
            const auto init = reinterpret_cast<CrabePluginInitFn>(
                GetProcAddress(static_cast<HMODULE>(record.module), CRABE_PLUGIN_INIT_SYMBOL));
            if (!init)
                continue;

            const auto shutdown = reinterpret_cast<CrabePluginShutdownFn>(
                GetProcAddress(static_cast<HMODULE>(record.module), CRABE_PLUGIN_SHUTDOWN_SYMBOL));

            auto entry = std::make_unique<Entry>();
            entry->api = this;
            entry->module = record.module;
            entry->name = utf8FileName(record.path);
            entry->owner = pluginOwnerId(entry->name);
            entry->shutdown = shutdown;
            entry->table.size = sizeof(CrabePluginApi);
            entry->table.version = CRABE_PLUGIN_API_VERSION;
            entry->table.loaderVersion = crabe::version::String.data();
            entry->table.pluginName = entry->name.c_str();
            entry->table.log = &apiLog;
            entry->table.installHook = &apiInstallHook;
            entry->table.removeHooks = &apiRemoveHooks;
            entry->table.runLua = &apiRunLua;
            entry->table.setValue = &apiSetValue;
            entry->table.getValue = &apiGetValue;
            entry->table.onPresent = &apiOnPresent;
            entry->table.onBeforeResize = &apiOnBeforeResize;
            entry->table.guardedCall = &apiGuardedCall;
            entry->table.breadcrumb = &apiBreadcrumb;
            entry->table.onFrame = &apiOnFrame;
            entry->table.onEvent = &apiOnEvent;
            entry->table.takeValue = &apiTakeValue;
            entry->table.onValueChanged = &apiOnValueChanged;
            entry->table.runLuaEx = &apiRunLuaEx;
            entry->table.registerLuaNative = &apiRegisterLuaNative;
            entry->table.getEnvInfo = &apiGetEnvInfo;
            entry->table.getConfigValue = &apiGetConfigValue;

            const CrabePluginApi* table = &entry->table;
            const std::string name = entry->name;
            {
                TableIndex& index = tables();
                const std::lock_guard tablesLock(index.mutex);
                index.entries.emplace(table, entry.get());
            }
            {
                const std::lock_guard lock(_mutex);
                _entries.push_back(std::move(entry));
            }

            const DWORD exception = callInitGuarded(init, table);
            if (exception != 0) {
                _host.log(CRABE_LOG_ERROR,
                          std::format("PluginApi: {} raised exception 0x{:08X} in CrabePluginInit; the plugin stays "
                                      "loaded but may not work.", name, exception));
                continue;
            }
            _host.log(CRABE_LOG_INFO, std::format("PluginApi: {} started with plugin API v{}.", name,
                                                  CRABE_PLUGIN_API_VERSION));
            ++started;
        }
        return started;
    }

    void PluginApi::shutdownPlugins() noexcept
    {
        std::vector<Entry*> order;
        try {
            const std::lock_guard lock(_mutex);
            order.reserve(_entries.size());
            for (auto it = _entries.rbegin(); it != _entries.rend(); ++it) {
                if ((*it)->shutdown)
                    order.push_back(it->get());
            }
        } catch (...) {
            return;
        }

        for (Entry* entry : order) {
            if (entry->shutdownDone.exchange(true))
                continue;
            const DWORD exception = callShutdownGuarded(entry->shutdown, &entry->table);
            if (exception != 0) {
                try {
                    _host.log(CRABE_LOG_ERROR,
                              std::format("PluginApi: {} raised exception 0x{:08X} in CrabePluginShutdown.",
                                          entry->name, exception));
                } catch (...) {
                }
            }
        }
    }

    void PluginApi::setValue(const std::string& key, std::optional<std::string> value)
    {
        std::optional<std::string> copy;
        {
            const std::lock_guard lock(_mutex);
            if (value) {
                copy = *value;
                _values.insert_or_assign(key, std::move(*value));
            } else {
                _values.erase(key);
            }
            if (_pendingValueChanges.size() >= kMaxPendingValueChanges)
                _pendingValueChanges.erase(_pendingValueChanges.begin());
            _pendingValueChanges.emplace_back(key, copy);
        }
        notifyValueChange(key, copy);
    }

    std::optional<std::string> PluginApi::value(const std::string& key) const
    {
        const std::lock_guard lock(_mutex);
        const auto it = _values.find(key);
        if (it == _values.end())
            return std::nullopt;
        return it->second;
    }

    std::optional<std::string> PluginApi::takeValue(const std::string& key)
    {
        std::optional<std::string> taken;
        {
            const std::lock_guard lock(_mutex);
            const auto it = _values.find(key);
            if (it == _values.end())
                return std::nullopt;
            taken = std::move(it->second);
            _values.erase(it);
            if (_pendingValueChanges.size() >= kMaxPendingValueChanges)
                _pendingValueChanges.erase(_pendingValueChanges.begin());
            _pendingValueChanges.emplace_back(key, std::nullopt);
        }
        notifyValueChange(key, std::nullopt);
        return taken;
    }

    std::vector<std::pair<std::string, std::optional<std::string>>> PluginApi::drainValueChanges()
    {
        std::vector<std::pair<std::string, std::optional<std::string>>> drained;
        const std::lock_guard lock(_mutex);
        drained.swap(_pendingValueChanges);
        return drained;
    }

    void PluginApi::notifyValueChange(const std::string& key, const std::optional<std::string>& newValue)
    {
        struct Target {
            ValueWatcher* watcher;
            Entry* entry;
            CrabeValueChangedFn callback;
            void* user;
        };
        std::vector<Target> targets;
        {
            const std::lock_guard lock(_mutex);
            for (const std::unique_ptr<ValueWatcher>& watcher : _valueWatchers) {
                if (watcher->disabled.load(std::memory_order_relaxed))
                    continue;
                if (watcher->prefix.empty() || key.starts_with(watcher->prefix))
                    targets.push_back({watcher.get(), watcher->entry, watcher->callback, watcher->user});
            }
        }
        const char* valuePtr = newValue ? newValue->c_str() : nullptr;
        for (const Target& target : targets) {
            const DWORD exception = callValueChangedGuarded(target.callback, key.c_str(), valuePtr, target.user);
            if (exception != 0 && !target.watcher->disabled.exchange(true)) {
                try {
                    _host.log(CRABE_LOG_ERROR,
                              std::format("PluginApi: {} raised exception 0x{:08X} in its onValueChanged callback; "
                                          "the watcher is disabled until the game restarts.",
                                          target.entry->name, exception));
                } catch (...) {
                }
            }
        }
    }

    void PluginApi::dispatchPresent(void* swapChain, std::uint32_t flags) noexcept
    {
        const RenderCallbacks* callbacks = _render.load(std::memory_order_acquire);
        if (!callbacks)
            return;
        for (const RenderCallbacks::Present& slot : callbacks->present) {
            if (slot.entry->presentOff.load(std::memory_order_relaxed))
                continue;
            const DWORD exception = callPresentGuarded(slot.callback, swapChain, flags, slot.user);
            if (exception != 0)
                disableRenderCallbacks(*slot.entry, "Present", exception);
        }
    }

    void PluginApi::dispatchBeforeResize(void* swapChain) noexcept
    {
        const RenderCallbacks* callbacks = _render.load(std::memory_order_acquire);
        if (!callbacks)
            return;
        for (const RenderCallbacks::Resize& slot : callbacks->resize) {
            if (slot.entry->resizeOff.load(std::memory_order_relaxed))
                continue;
            const DWORD exception = callResizeGuarded(slot.callback, swapChain, slot.user);
            if (exception != 0)
                disableRenderCallbacks(*slot.entry, "ResizeBuffers", exception);
        }
    }

    void PluginApi::dispatchFrame(double dt) noexcept
    {
        _lastGameFrameMs.store(steadyNowMs(), std::memory_order_release);
        runFrameCallbacks(dt);
    }

    void PluginApi::dispatchFrameFromPresentIfIdle(double dt) noexcept
    {
        const std::int64_t last = _lastGameFrameMs.load(std::memory_order_acquire);
        const std::int64_t now = steadyNowMs();
        if (last != 0 && (now - last) < kFrameFallbackIdleMs)
            return;
        runFrameCallbacks(dt);
    }

    void PluginApi::runFrameCallbacks(double dt) noexcept
    {
        const FrameCallbacks* callbacks = _frames.load(std::memory_order_acquire);
        if (!callbacks)
            return;
        for (const FrameCallbacks::Slot& slot : callbacks->slots) {
            if (slot.entry->frameOff.load(std::memory_order_relaxed))
                continue;
            const DWORD exception = callFrameGuarded(slot.callback, dt, slot.user);
            if (exception != 0)
                disableFrameCallback(*slot.entry, exception);
        }
    }

    void PluginApi::dispatchEvent(std::string_view eventName, std::string_view payload) noexcept
    {
        struct Target {
            EventSub* sub;
            Entry* entry;
            CrabeEventFn callback;
            void* user;
        };
        std::vector<Target> targets;
        std::string nameCopy;
        std::string payloadCopy;
        try {
            nameCopy = std::string(eventName);
            payloadCopy = std::string(payload);
            const std::lock_guard lock(_mutex);
            for (const std::unique_ptr<EventSub>& sub : _eventSubs) {
                if (sub->disabled.load(std::memory_order_relaxed))
                    continue;
                if (sub->eventName == "*" || sub->eventName == eventName)
                    targets.push_back({sub.get(), sub->entry, sub->callback, sub->user});
            }
        } catch (...) {
            return;
        }
        const char* payloadPtr = payloadCopy.empty() ? nullptr : payloadCopy.c_str();
        for (const Target& target : targets) {
            const DWORD exception = callEventGuarded(target.callback, nameCopy.c_str(), payloadPtr, target.user);
            if (exception != 0 && !target.sub->disabled.exchange(true)) {
                try {
                    _host.log(CRABE_LOG_ERROR,
                              std::format("PluginApi: {} raised exception 0x{:08X} in its onEvent('{}') callback; "
                                          "the subscription is disabled until the game restarts.",
                                          target.entry->name, exception, nameCopy));
                } catch (...) {
                }
            }
        }
    }

    void PluginApi::publishRenderCallbacks()
    {
        auto callbacks = std::make_unique<RenderCallbacks>();
        for (const std::unique_ptr<Entry>& entry : _entries) {
            if (entry->present)
                callbacks->present.push_back({entry.get(), entry->present, entry->presentUser});
            if (entry->resize)
                callbacks->resize.push_back({entry.get(), entry->resize, entry->resizeUser});
        }
        _render.store(callbacks.get(), std::memory_order_release);
        _publishedRender.push_back(std::move(callbacks));
    }

    void PluginApi::publishFrameCallbacks()
    {
        auto callbacks = std::make_unique<FrameCallbacks>();
        for (const std::unique_ptr<Entry>& entry : _entries) {
            if (entry->frame)
                callbacks->slots.push_back({entry.get(), entry->frame, entry->frameUser});
        }
        _frames.store(callbacks.get(), std::memory_order_release);
        _publishedFrames.push_back(std::move(callbacks));
    }

    void PluginApi::disableRenderCallbacks(Entry& entry, std::string_view event, unsigned long exception) noexcept
    {
        const bool fromResize = event == "ResizeBuffers";
        const bool already = fromResize ? entry.resizeOff.exchange(true) : entry.presentOff.exchange(true);
        if (fromResize)
            entry.presentOff.store(true);
        if (already)
            return;
        const std::string_view effect = fromResize
            ? "its render callbacks are off until the game restarts."
            : "its Present callback is off until the game restarts; its ResizeBuffers callback still runs.";
        try {
            _host.log(CRABE_LOG_ERROR, std::format("PluginApi: {} raised exception 0x{:08X} in its {} callback; {}",
                                                   entry.name, exception, event, effect));
        } catch (...) {
        }
    }

    void PluginApi::disableFrameCallback(Entry& entry, unsigned long exception) noexcept
    {
        if (entry.frameOff.exchange(true))
            return;
        try {
            _host.log(CRABE_LOG_ERROR,
                      std::format("PluginApi: {} raised exception 0x{:08X} in its onFrame callback; "
                                  "it is off until the game restarts.",
                                  entry.name, exception));
        } catch (...) {
        }
    }

} // namespace crabe::application
