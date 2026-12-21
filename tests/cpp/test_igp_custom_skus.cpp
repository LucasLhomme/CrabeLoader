/*
** CrabeLoader
** File description:
** Unit tests for custom avatar SKU registration, GetIGPType classification, and config flags.
** Runs offline against gateway.cpp, game_profile.cpp, and config.cpp with no game process.
**
** Authors: @LucasLhomme
*/

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "application/scripting/gateway.hpp"
#include "domain/runtime/config.hpp"
#include "domain/game_profile.hpp"

namespace {

namespace gateway = crabe::application::gateway;
namespace domain = crabe::domain;

int g_checks = 0;

void require(bool condition, const std::string& message)
{
    ++g_checks;
    if (!condition) {
        std::cerr << "[FAILED] " << message << std::endl;
        std::exit(1);
    }
}

void testResolveAndClassifyCustomSkus()
{
    gateway::clearCustomAvatarSkus();

    std::vector<gateway::Entry> entries;
    gateway::Entry derived;
    derived.name = "CustomAlpha";
    derived.origin = "test/alpha.lua";
    entries.push_back(derived);

    gateway::Entry explicitSku;
    explicitSku.name = "CustomBeta";
    explicitSku.sku = "1000555";
    explicitSku.origin = "test/beta.lua";
    entries.push_back(explicitSku);

    gateway::Entry nonNumeric;
    nonNumeric.name = "CustomGamma";
    nonNumeric.sku = "not-a-number";
    nonNumeric.origin = "test/gamma.lua";
    entries.push_back(nonNumeric);

    const auto issues = gateway::resolveSkus(entries);
    require(issues.empty(), "valid distinct entries resolve without issues");
    require(entries.size() == 3, "all three entries remain resolved");

    std::uint32_t derivedSku = 0;
    for (const auto& entry : entries) {
        if (entry.name == "CustomAlpha")
            derivedSku = static_cast<std::uint32_t>(std::stoul(entry.sku));
    }
    require(derivedSku >= 1000340u && derivedSku <= 1000999u,
            "derived custom SKU falls within 1000340..1000999");

    require(gateway::isCustomAvatarSku(derivedSku), "derived SKU is registered");
    require(gateway::isCustomAvatarSku(1000555u), "explicit numeric SKU is registered");
    require(!gateway::isCustomAvatarSku(0u), "zero SKU is never registered");
    require(!gateway::isCustomAvatarSku(1000200u), "unregistered vanilla-range SKU is not registered");

    bool fallbackCalled = false;
    const int customResult = gateway::classifyIgpType(derivedSku, [&](std::uint32_t) {
        fallbackCalled = true;
        return 0;
    });
    require(customResult == gateway::kIgpTypeAvatar && customResult == 12,
            "registered derived SKU classifies as avatar (12)");
    require(!fallbackCalled, "original function is not called for registered SKU");

    const int explicitResult = gateway::classifyIgpType(1000555u, [&](std::uint32_t) {
        fallbackCalled = true;
        return 0;
    });
    require(explicitResult == gateway::kIgpTypeAvatar && !fallbackCalled,
            "registered explicit SKU classifies as avatar without calling fallback");

    std::uint32_t passedId = 0;
    const int fallbackResult = gateway::classifyIgpType(1000200u, [&](std::uint32_t id) {
        fallbackCalled = true;
        passedId = id;
        return 7;
    });
    require(fallbackCalled && passedId == 1000200u && fallbackResult == 7,
            "unregistered SKU delegates to original and returns its exact value");

    gateway::clearCustomAvatarSkus();
    require(!gateway::isCustomAvatarSku(derivedSku), "clear removes derived SKU");
    require(!gateway::isCustomAvatarSku(1000555u), "clear removes explicit SKU");

    fallbackCalled = false;
    const int postClearResult = gateway::classifyIgpType(derivedSku, [&](std::uint32_t) {
        fallbackCalled = true;
        return 0;
    });
    require(fallbackCalled && postClearResult == 0,
            "after clear, previously registered SKU falls back to original");
}

void testConcurrentAccess()
{
    gateway::clearCustomAvatarSkus();
    constexpr std::uint32_t kStart = 1000400u;
    constexpr std::uint32_t kCount = 128u;
    std::atomic<bool> start{false};

    std::thread writer([&] {
        while (!start.load(std::memory_order_acquire)) {}
        for (std::uint32_t i = 0; i < kCount; ++i)
            gateway::registerCustomAvatarSku(kStart + i);
    });

    std::thread reader([&] {
        while (!start.load(std::memory_order_acquire)) {}
        for (std::uint32_t i = 0; i < kCount; ++i)
            (void)gateway::classifyIgpType(kStart + i, [](std::uint32_t) { return 0; });
    });

    start.store(true, std::memory_order_release);
    writer.join();
    reader.join();

    for (std::uint32_t i = 0; i < kCount; ++i)
        require(gateway::isCustomAvatarSku(kStart + i), "concurrently registered SKU is visible");

    gateway::clearCustomAvatarSkus();
}

void testProfileAndConfig()
{
    const auto profiles = domain::knownProfiles();
    require(!profiles.empty(), "at least one game profile is defined");
    require(profiles[0].getIgpTypeRva() == 0x009AB7B0u,
            "di3-gold profile exposes GetIGPType RVA 0x9AB7B0");

    const auto defaults = domain::Config::parse("", "crabe.toml");
    require(defaults.has_value() && defaults->igpCustomSkus(),
            "[fixes].igp_custom_skus defaults to true");

    const auto disabled = domain::Config::parse("[fixes]\nigp_custom_skus = false\n", "crabe.toml");
    require(disabled.has_value() && !disabled->igpCustomSkus(),
            "[fixes].igp_custom_skus can be disabled");
    require(disabled->getIgnoredKeys().empty(),
            "[fixes].igp_custom_skus is a known key");

    const auto typo = domain::Config::parse("[fixes]\nigp_custom_sku = false\n", "crabe.toml");
    require(typo.has_value() && typo->igpCustomSkus(),
            "typo in [fixes] leaves igp_custom_skus at default true");
    require(typo->getIgnoredKeys().size() == 1,
            "typo in [fixes] is reported as an ignored key");

    const auto generated = domain::Config::parse(domain::buildDefaultConfigText(), "crabe.toml");
    require(generated.has_value() && generated->igpCustomSkus(),
            "generated default crabe.toml enables igp_custom_skus");
    require(generated->getIgnoredKeys().empty(),
            "generated default crabe.toml contains no unknown keys");
}

} // namespace

int main()
{
    testResolveAndClassifyCustomSkus();
    testConcurrentAccess();
    testProfileAndConfig();

    std::cout << "[OK] test_igp_custom_skus: " << g_checks << " checks passed." << std::endl;
    return 0;
}
