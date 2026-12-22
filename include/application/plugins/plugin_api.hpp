/*
** CrabeLoader
** File description:
** Declares the bridge between .asi plugins and CrabeLoader: the table sdk/crabe_plugin.h describes.
** Hands each CrabePluginInit exporter its own table; keeps shared values and render callbacks.
** Reaches the log, hooks and Lua only through a PluginHost, so tests can stand in for the loader.
**
** Authors: @LucasLhomme, @lightningcal
*/

#ifndef CRABELOADER_APPLICATION_PLUGIN_API_HPP_
#define CRABELOADER_APPLICATION_PLUGIN_API_HPP_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "infrastructure/runtime/asi_loader.hpp"
#include "sdk/crabe_plugin.h"

namespace crabe::application {

    struct PluginEnvInfo {
        std::uint32_t exeTimeDateStamp{0};
        std::uint32_t exeSizeOfImage{0};
        std::uint32_t exeCheckSum{0};
        std::string gameRoot;
        std::string profileId;
        std::string profileName;
    };

    class PluginHost {
    public:
        virtual ~PluginHost() = default;

        /// Writes one line already prefixed with the plugin's name, at a CRABE_LOG_* level.
        virtual void log(int level, std::string_view line) = 0;

        /// Installs a hook owned by `owner`; returns false when the registry refuses it.
        virtual bool installHook(const std::string& owner, std::string_view name, void* target, void* detour,
                                 void** original) = 0;

        /// Removes every hook `owner` installed and returns how many there were.
        virtual std::size_t removeHooks(const std::string& owner) = 0;

        /// Queues a Lua chunk to run on the script thread; `owner` names it in error messages.
        virtual void queueLua(const std::string& owner, std::string code) = 0;

        /// Queues a Lua chunk with an optional result/error callback delivered on the script thread.
        virtual void queueLuaEx(const std::string& owner, std::string code,
                                std::function<void(bool ok, const std::string& result)> onResult)
        {
            (void)onResult;
            queueLua(owner, std::move(code));
        }

        /// Runs `action` under an SEH guard, populating `outFault` when a hardware fault is trapped.
        virtual bool runGuarded(const std::function<void()>& action, const char* contextLabel,
                                CrabeFaultInfo* outFault)
        {
            (void)action;
            (void)contextLabel;
            (void)outFault;
            return false;
        }

        /// Pushes a diagnostic breadcrumb tagged with the calling thread into the crash reporter.
        virtual void pushBreadcrumb(std::string_view message)
        {
            (void)message;
        }

        /// Registers (or queues until Lua is ready) a C function as `tableName.fieldName`.
        virtual bool registerLuaNative(const std::string& tableName, const std::string& fieldName,
                                       CrabeLuaCFunction fn)
        {
            (void)tableName;
            (void)fieldName;
            (void)fn;
            return false;
        }

        /// Returns environment metadata for `CrabePluginApi::getEnvInfo`.
        [[nodiscard]] virtual PluginEnvInfo envInfo() const
        {
            return {};
        }

        /// Reads a scalar value from `crabe.toml` by dotted key for `CrabePluginApi::getConfigValue`.
        [[nodiscard]] virtual std::optional<std::string> configValue(std::string_view dottedKey) const
        {
            (void)dottedKey;
            return std::nullopt;
        }
    };

    class PluginApi final {
    public:
        explicit PluginApi(PluginHost& host);
        ~PluginApi();

        PluginApi(const PluginApi&) = delete;
        PluginApi& operator=(const PluginApi&) = delete;

        /// The instance the running loader uses, backed by the real log, hook registry and Lua queue.
        [[nodiscard]] static PluginApi& get();

        /// Calls CrabePluginInit of every loaded plugin that exports it, once per plugin, under an SEH guard.
        /// Returns how many plugins received a table.
        std::size_t startPlugins(const std::vector<crabe::infrastructure::AsiLoadRecord>& records);

        /// Calls CrabePluginShutdown (when exported) in reverse load order, each once under SEH.
        void shutdownPlugins() noexcept;

        /// Sets a shared value; an empty optional erases the key. Notifies watchers outside the lock.
        void setValue(const std::string& key, std::optional<std::string> value);

        /// Returns a shared value, or nothing when the key is not set.
        [[nodiscard]] std::optional<std::string> value(const std::string& key) const;

        /// Atomically reads and erases a shared value under the same lock as setValue/value.
        [[nodiscard]] std::optional<std::string> takeValue(const std::string& key);

        /// Drains shared value changes recorded since the previous call (for Lua Crabe.Plugins.watch).
        [[nodiscard]] std::vector<std::pair<std::string, std::optional<std::string>>> drainValueChanges();

        /// Calls every plugin's Present callback in load order, each under SEH. Takes no lock: safe in Present.
        void dispatchPresent(void* swapChain, std::uint32_t flags) noexcept;

        /// Calls every plugin's ResizeBuffers callback in load order, each under SEH. Takes no lock.
        void dispatchBeforeResize(void* swapChain) noexcept;

        /// Calls every plugin's onFrame callback from the game script thread, each under SEH.
        void dispatchFrame(double dt) noexcept;

        /// Fallback invoked from Present when no game-thread dispatchFrame has run recently.
        void dispatchFrameFromPresentIfIdle(double dt) noexcept;

        /// Dispatches a lifecycle event to every matching plugin onEvent subscriber, each under SEH.
        void dispatchEvent(std::string_view eventName, std::string_view payload = {}) noexcept;

        struct Entry;
        struct RenderCallbacks;
        struct FrameCallbacks;
        struct EventSub;
        struct ValueWatcher;

    private:
        static constexpr std::size_t kMaxPendingValueChanges = 256;
        static constexpr std::int64_t kFrameFallbackIdleMs = 500;

        PluginHost& _host;
        mutable std::mutex _mutex;
        std::vector<std::unique_ptr<Entry>> _entries;
        std::map<std::string, std::string> _values;
        std::vector<std::pair<std::string, std::optional<std::string>>> _pendingValueChanges;
        std::atomic<const RenderCallbacks*> _render{nullptr};
        std::vector<std::unique_ptr<const RenderCallbacks>> _publishedRender;
        std::atomic<const FrameCallbacks*> _frames{nullptr};
        std::vector<std::unique_ptr<const FrameCallbacks>> _publishedFrames;
        std::atomic<std::int64_t> _lastGameFrameMs{0};
        std::vector<std::unique_ptr<EventSub>> _eventSubs;
        std::vector<std::unique_ptr<ValueWatcher>> _valueWatchers;
        std::optional<PluginEnvInfo> _cachedEnv;

        /// Rebuilds the render callback list from every entry and publishes it; call with _mutex held.
        void publishRenderCallbacks();

        /// Rebuilds the frame callback list from every entry and publishes it; call with _mutex held.
        void publishFrameCallbacks();

        /// Dispatches `dt` to the published frame callback list without holding _mutex.
        void runFrameCallbacks(double dt) noexcept;

        /// Records a value change for Lua watchers (call with _mutex held) and snapshots matching C watchers.
        void notifyValueChange(const std::string& key, const std::optional<std::string>& newValue);

        /// Logs a render callback's fault once. A Present fault stops Present only, so the plugin can still release
        /// its buffers on resize; a ResizeBuffers fault stops both.
        void disableRenderCallbacks(Entry& entry, std::string_view event, unsigned long exception) noexcept;

        /// Logs a frame callback fault once and disables that plugin's onFrame callback.
        void disableFrameCallback(Entry& entry, unsigned long exception) noexcept;

        friend struct PluginApiAccess;
    };

    /// Returns the owner id the hook registry records for a plugin file name ("plugin:my_plugin.asi").
    [[nodiscard]] std::string pluginOwnerId(std::string_view pluginName);

} // namespace crabe::application

#endif /* !CRABELOADER_APPLICATION_PLUGIN_API_HPP_ */
