#include "engine/profiles.hpp"
#include "engine/di2/addresses.hpp"
#include "engine/di3/addresses.hpp"
using namespace crabe::engine;
static_assert(identifyVersion(0x58535B84,0x1511000)==GameVersion::di1);
static_assert(identifyVersion(0x58544921,0x184D000)==GameVersion::di2);
static_assert(identifyVersion(0x5851C5D1,0x209B000)==GameVersion::di3);
static_assert(!identify(0x58544921,0x1511000));
static_assert(!identify(0,0));
static_assert(profiles[0].backendIntegrated && profiles[1].backendIntegrated == di2Compiled && profiles[2].backendIntegrated == di3Compiled);
static_assert(!profiles[0].archiveOverlay && !profiles[1].archiveOverlay && !profiles[2].archiveOverlay);
static_assert(resolveRva(0x400000,0x184D000,di2::loadRva)==0x41E150);
static_assert(resolveRva(0x400000,0x209B000,di3::loadRva)==0x41FAF0);
static_assert(!resolveRva(0,100,1));
static_assert(!resolveRva(100,100,0));
static_assert(!resolveRva(100,100,100));
static_assert(!resolveRva(100,100,99,2));
static_assert(!resolveRva(100,100,1,0));
static_assert(!resolveRva(UINTPTR_MAX,100,1));
static_assert(!resolveRva(UINTPTR_MAX-2,100,1,3));
int main() {}
