#pragma once
#include "engine/profiles.hpp"
namespace crabe::engine {
enum class Availability { unavailable, compiled, experimental };
struct Capabilities { Availability backend, screenshot, looseAssets, vaoRegistry, vaoNative; };
constexpr Capabilities capabilities(GameVersion game) {
 for(auto& p:profiles) if(p.game==game && p.backendIntegrated) return {Availability::compiled,Availability::compiled,Availability::compiled,Availability::experimental,Availability::unavailable};
 return {Availability::unavailable,Availability::unavailable,Availability::unavailable,Availability::unavailable,Availability::unavailable};
}
}
