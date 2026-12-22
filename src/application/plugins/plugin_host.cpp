/*
** CrabeLoader
** File description:
** The PluginHost the running loader gives plugins: loader.log, the hook registry, the Lua queue.
** Kept apart from plugin_api.cpp so the API's tests can run without a game or a Lua state.
** Owns nothing; every call is forwarded to the singleton that does the work.
**
** Authors: @LucasLhomme
*/

#include "application/plugins/plugin_api.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "application/loader/loader.hpp"
#include "domain/runtime/config.hpp"
#include "domain/game_profile.hpp"
#include "infrastructure/runtime/asi_loader.hpp"
#include "infrastructure/diagnostics/crash_handler.hpp"
#include "infrastructure/diagnostics/crash_reporter.hpp"
#include "infrastructure/hooking/hook_registry.hpp"
#include "shared/logger.hpp"

namespace crabe::application {

    namespace {

        /// Converts a filesystem path to UTF-8 text.
        std::string pathToUtf8(const std::filesystem::path& path)
        {
            const std::u8string text = path.u8string();
            return std::string(text.begin(), text.end());
        }

        class LoaderPluginHost final : public PluginHost {
        public:
            /// Writes to loader.log at the matching level.
            void log(int level, std::string_view line) override
            {
                crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
                switch (level) {
                    case CRABE_LOG_DEBUG:
                        logger.debug("{}", line);
                        break;
                    case CRABE_LOG_WARNING:
                        logger.warning("{}", line);
                        break;
                    case CRABE_LOG_ERROR:
                        logger.error("{}", line);
                        break;
                    default:
                        logger.info("{}", line);
                        break;
                }
            }

            /// Installs through the core registry, logging reservation or collision refusals clearly.
            bool installHook(const std::string& owner, std::string_view name, void* target, void* detour,
                             void** original) override
            {
                const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(target);
                const auto installed = crabe::infrastructure::coreRegistry().install(
                    owner, name, address, detour, original);
                if (!installed) {
                    crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();
                    if (installed.error() == crabe::infrastructure::HookError::AddressReserved) {
                        const auto reserved = crabe::infrastructure::coreRegistry().findReservation(address);
                        logger.error("PluginApi: {} refused to hook reserved core address 0x{:08X} ({}) -- "
                                     "reserved by '{}' (owner '{}').",
                                     owner, address, name,
                                     reserved ? reserved->name : "core",
                                     reserved ? reserved->owner : "unknown");
                    } else {
                        logger.warning("PluginApi: {} could not hook 0x{:08X} ({}): {}.", owner, address, name,
                                       crabe::infrastructure::describe(installed.error()));
                    }
                }
                return installed.has_value();
            }

            /// Removes through the core registry.
            std::size_t removeHooks(const std::string& owner) override
            {
                return crabe::infrastructure::coreRegistry().removeAllOwnedBy(owner);
            }

            /// Queues on the loader, which runs it on the script thread.
            void queueLua(const std::string& owner, std::string code) override
            {
                Loader::get().queuePluginSnippet(owner, std::move(code));
            }

            /// Queues on the loader with a result/error callback delivered on the script thread.
            void queueLuaEx(const std::string& owner, std::string code,
                            std::function<void(bool ok, const std::string& result)> onResult) override
            {
                Loader::get().queuePluginSnippet(owner, std::move(code), std::move(onResult));
            }

            /// Runs through CrashHandler::runGuarded and copies any trapped fault info out.
            bool runGuarded(const std::function<void()>& action, const char* contextLabel,
                            CrabeFaultInfo* outFault) override
            {
                crabe::infrastructure::CrashHandler::FaultInfo fault{};
                const bool ok = crabe::infrastructure::CrashHandler::runGuarded(
                    action, contextLabel, outFault ? &fault : nullptr);
                if (!ok && outFault) {
                    outFault->code = fault.code;
                    outFault->address = fault.address;
                }
                return ok;
            }

            /// Appends a breadcrumb to the crash reporter ring buffer.
            void pushBreadcrumb(std::string_view message) override
            {
                crabe::infrastructure::CrashReporter::pushBreadcrumb(message);
            }

            /// Registers (or queues until Lua init) a C function in a Lua global table.
            bool registerLuaNative(const std::string& tableName, const std::string& fieldName,
                                   CrabeLuaCFunction fn) override
            {
                return Loader::get().registerPluginNative(tableName, fieldName, fn);
            }

            /// Collects game root, active profile, and PE identity of the running executable.
            [[nodiscard]] PluginEnvInfo envInfo() const override
            {
                PluginEnvInfo info;
                std::filesystem::path root = crabe::infrastructure::AsiLoader::get().gameRoot();
                if (root.empty())
                    root = std::filesystem::current_path();
                info.gameRoot = pathToUtf8(root);

                const crabe::domain::PeIdentity identity = crabe::domain::runningGameIdentity();
                info.exeTimeDateStamp = identity.timeDateStamp;
                info.exeSizeOfImage = identity.sizeOfImage;
                info.exeCheckSum = identity.checkSum;

                if (const crabe::domain::GameProfile* profile = crabe::domain::activeProfile()) {
                    info.profileId = std::string(profile->id);
                    info.profileName = std::string(profile->displayName);
                }
                return info;
            }

            /// Looks up a scalar value in the active Crabe/crabe.toml configuration.
            [[nodiscard]] std::optional<std::string> configValue(std::string_view dottedKey) const override
            {
                return crabe::domain::Config::active().value(dottedKey);
            }
        };

    } // namespace

    PluginApi& PluginApi::get()
    {
        static LoaderPluginHost* host = std::make_unique<LoaderPluginHost>().release();
        static PluginApi* instance = std::make_unique<PluginApi>(*host).release();
        return *instance;
    }

} // namespace crabe::application
