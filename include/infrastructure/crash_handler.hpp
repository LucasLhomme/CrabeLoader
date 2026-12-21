/*
** CrabeLoader
** File description:
** Declares the SEH guard that lets a hardware fault be survived instead of ending the game.
** MSVC forbids C++ unwinding in a function holding __try, hence this deliberately thin shell.
** Writes no report; what gets recorded is infrastructure/crash_reporter.hpp.
**
** Authors: @LucasLhomme
*/

#ifndef CRASH_HANDLER_HPP_
#define CRASH_HANDLER_HPP_

#include <cstdint>
#include <functional>

namespace crabe::infrastructure {

class CrashHandler final {
public:
    struct FaultInfo {
        std::uint32_t code{0};
        const void* address{nullptr};
    };

    CrashHandler() = delete;

    /// Runs an action inside an SEH try-except guard to catch hardware faults.
    static bool runGuarded(const std::function<void()>& action, const char* contextLabel);

    /// Runs an action inside an SEH guard, populating `outFault` when a fault is trapped.
    static bool runGuarded(const std::function<void()>& action, const char* contextLabel,
                           FaultInfo* outFault);
};

} // namespace crabe::infrastructure

#endif
