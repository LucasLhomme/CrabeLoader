// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <windows.h>
#include "engine/profiles.hpp"

namespace crabe::loader {

using engine::GameVersion;
using engine::identifyVersion;

class Di2Backend {
public:
    static void initialize(HMODULE plugin, HMODULE host);
};

class Di1Backend {
public:
    static void initialize(HMODULE plugin, HMODULE host);
};

}
