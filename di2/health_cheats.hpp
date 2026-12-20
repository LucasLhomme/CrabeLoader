#pragma once
#include <cstdint>
using HealthCheatLog=void(*)(const char*,...);
void registerHealthCheats(void* L,HealthCheatLog log);
// Deterministic HUD voting policy, independently testable from native hooks.
std::uintptr_t chooseHealthTarget(const std::uintptr_t* values,unsigned count);
