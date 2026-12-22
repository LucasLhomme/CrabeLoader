/*
** CrabeLoader
** File description:
** Traces the engine named-message dispatcher and reports the names matching a watch prefix.
** A native is registered by emitted code, so its address sits six bytes before the push naming it.
** Handles no message; it observes and always forwards to the real dispatcher.
**
** Authors: @LucasLhomme
*/

#include <cstring>
#include <format>
#include <windows.h>

#include "infrastructure/hooking/memory.hpp"
#include "infrastructure/hooking/message_hook.hpp"
#include "shared/logger.hpp"

namespace crabe::infrastructure {

namespace {
    constexpr size_t kMaxRecorded = 200;
}

// Returns the singleton instance of the MessageHook.
MessageHook& MessageHook::get()
{
    static MessageHook instance;
    return instance;
}

// Resolves the engine named-message dispatcher function address.
uintptr_t MessageHook::resolveDispatcher()
{
    for (uintptr_t nameAddr = crabe::memory::findString("System_StartButtonPushed"); nameAddr;
        nameAddr = crabe::memory::findString("System_StartButtonPushed", nameAddr)) {

        char pattern[32];
        std::snprintf(pattern, sizeof(pattern), "68 %02X %02X %02X %02X",
                    static_cast<unsigned>(nameAddr & 0xFF),
                    static_cast<unsigned>((nameAddr >> 8) & 0xFF),
                    static_cast<unsigned>((nameAddr >> 16) & 0xFF),
                    static_cast<unsigned>((nameAddr >> 24) & 0xFF));

        for (uintptr_t push = crabe::memory::patternScan(pattern); push;
            push = crabe::memory::patternScan(pattern, nullptr, push)) {

            if (!crabe::memory::isReadable(push - 7, 7)) continue;
            if (*reinterpret_cast<const uint8_t*>(push - 7) != 0xB8) continue;

            auto native = *reinterpret_cast<const uintptr_t*>(push - 6);
            if (!crabe::memory::isReadable(native, 64)) continue;

            std::vector<uintptr_t> calls = crabe::memory::findCalls(native, 64);
            if (calls.size() >= 4) return calls[3];
        }
    }
    return 0;
}

// Installs the detour on the engine message dispatcher.
bool MessageHook::initialize()
{
    crabe::shared::Logger& logger = crabe::shared::Logger::getInstance();

    uintptr_t dispatcher = resolveDispatcher();
    if (!dispatcher) {
        logger.warning("MessageHook: could not resolve the message dispatcher; tracing disabled.");
        return false;
    }

    if (!_hook.install(reinterpret_cast<void*>(dispatcher), reinterpret_cast<void*>(&MessageHook::hkDispatch),
                       "MessageHook::dispatch")) {
        logger.error("MessageHook: failed to hook the dispatcher at 0x{:X}.", dispatcher);
        return false;
    }

    logger.info("MessageHook: tracing message dispatch @ 0x{:X} (RVA 0x{:X}).",
                dispatcher, dispatcher - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
    return true;
}

// Removes the hook on the engine message dispatcher.
void MessageHook::uninitialize()
{
    _hook.remove();
}

// Adds a substring filter to trace dispatched messages.
void MessageHook::watch(const std::string& substring)
{
    std::lock_guard<std::mutex> lock(_mutex);
    _watched.push_back(substring);
    _watchCount.store(_watched.size(), std::memory_order_relaxed);
}

// Clears all recorded message dispatches.
void MessageHook::clear()
{
    std::lock_guard<std::mutex> lock(_mutex);
    _recorded.clear();
}

// Detour function invoked when the engine dispatches a named message.
void __fastcall MessageHook::hkDispatch(void* self, void* edx, const char* name, int arg1, int arg2)
{
    MessageHook& hook = get();
    auto original = reinterpret_cast<t_dispatch>(hook._hook.getOriginal());

    if (hook._watchCount.load(std::memory_order_relaxed) == 0) {
        if (original) original(self, edx, name, arg1, arg2);
        return;
    }

    if (name && crabe::memory::isReadable(reinterpret_cast<uintptr_t>(name), 1)) {
        std::lock_guard<std::mutex> lock(hook._mutex);

        for (const auto& needle : hook._watched) {
            if (!std::strstr(name, needle.c_str())) continue;
            if (hook._recorded.size() < kMaxRecorded)
                hook._recorded.push_back(std::format("{}({},{})", name, arg1, arg2));
            break;
        }
    }

    if (original) original(self, edx, name, arg1, arg2);
}

// Generates a formatted report containing all captured message dispatches.
std::string MessageHook::report() const
{
    std::lock_guard<std::mutex> lock(_mutex);

    std::string out;
    for (size_t i = 0; i < _recorded.size(); ++i) {
        if (i) out += " | ";
        out += _recorded[i];
    }
    return out;
}

} // namespace crabe::infrastructure

