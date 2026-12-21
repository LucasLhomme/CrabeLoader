/*
** CrabeLoader
** File description:
** Declares PEB module snapshotting, symbol lookup, register dumping, and stack walking helpers.
** Performs zero loader-lock calls and zero heap allocations so fault-time logging stays safe.
** Writes only through FileSink; owns no exception handlers or report file lifecycle state.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_INFRASTRUCTURE_DIAGNOSTICS_CRASH_STACKWALK_HPP_
#define CRABELOADER_INFRASTRUCTURE_DIAGNOSTICS_CRASH_STACKWALK_HPP_

#include <cstddef>
#include <cstdint>

#include <windows.h>

#include "infrastructure/diagnostics/crash_sink.hpp"

namespace crabe::infrastructure::crash {

inline constexpr std::size_t kMaxModules = 256;
inline constexpr std::size_t kModuleNameCapacity = 64;

struct ModuleEntry {
    std::uintptr_t base{0};
    std::uint32_t size{0};
    char name[kModuleNameCapacity]{};
};

// Safely snapshots loaded modules via the PEB without acquiring the loader lock.
void snapshotModules() noexcept;

// Returns the number of modules recorded in the latest snapshot.
[[nodiscard]] std::size_t moduleCount() noexcept;

// Returns the module entry at index, or nullptr if out of range.
[[nodiscard]] const ModuleEntry* moduleAt(std::size_t index) noexcept;

// Finds the snapshotted module containing address, or nullptr if none matches.
[[nodiscard]] const ModuleEntry* findModule(std::uintptr_t address) noexcept;

// Writes address as module+0xRVA or <no-module>+0xADDR.
void writeAddress(FileSink& sink, std::uintptr_t address) noexcept;

// Writes the full loaded module list into sink.
void writeModules(FileSink& sink) noexcept;

// Writes x86 general-purpose and segment registers from context.
void writeRegisters(FileSink& sink, const CONTEXT& context) noexcept;

// Walks the x86 call stack and falls back to a bounded raw scan when few frames are recovered.
void writeStack(FileSink& sink, const CONTEXT& context, bool symbolsReady) noexcept;

} // namespace crabe::infrastructure::crash

#endif // CRABELOADER_INFRASTRUCTURE_DIAGNOSTICS_CRASH_STACKWALK_HPP_
