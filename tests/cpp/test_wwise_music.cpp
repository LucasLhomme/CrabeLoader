/*
** CrabeLoader
** File description:
** Unit tests for the Wwise music stream seek-loop fix caller matcher, prologue check, and config.
** Runs offline against patch_wwise_music.hpp, game_profile.cpp, and config.cpp with no game process.
**
** Authors: @LucasLhomme
*/

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

#include "domain/runtime/config.hpp"
#include "domain/game_profile.hpp"
#include "infrastructure/patch/patch_wwise_music.hpp"

namespace {

namespace domain = crabe::domain;
namespace patch = crabe::infrastructure::patch;

int g_checks = 0;

void require(bool condition, const std::string& message)
{
    ++g_checks;
    if (!condition) {
        std::cerr << "[FAILED] " << message << std::endl;
        std::exit(1);
    }
}

void testCallerMatcher()
{
    constexpr std::uintptr_t kBase = 0x00400000u;
    constexpr std::uint32_t kCallerRva = 0x015745F2u;

    require(patch::shouldSuppressMusicSeek(kBase + kCallerRva, kBase, kCallerRva),
            "exact return address match suppresses seek");
    require(!patch::shouldSuppressMusicSeek(kBase + kCallerRva + 1, kBase, kCallerRva),
            "offset return address (+1) passes through");
    require(!patch::shouldSuppressMusicSeek(kBase + kCallerRva - 1, kBase, kCallerRva),
            "offset return address (-1) passes through");
    require(!patch::shouldSuppressMusicSeek(kCallerRva, 0u, kCallerRva),
            "zero module base never suppresses");
    require(!patch::shouldSuppressMusicSeek(kBase, kBase, domain::kUnmeasured),
            "unmeasured caller RVA never suppresses");
    require(!patch::shouldSuppressMusicSeek(kBase - 1u, kBase, kCallerRva),
            "return address below module base never suppresses");
}

void testPrologueMatcher()
{
    require(patch::matchesMusicSeekPrologue(patch::kMusicSeekPrologue),
            "exact verified prologue matches");

    auto modified = patch::kMusicSeekPrologue;
    modified[0] = 0x90;
    require(!patch::matchesMusicSeekPrologue(modified),
            "modified first byte fails prologue check");

    modified = patch::kMusicSeekPrologue;
    modified.back() = 0x00;
    require(!patch::matchesMusicSeekPrologue(modified),
            "modified trailing byte fails prologue check");

    const std::array<std::uint8_t, 8> truncated{};
    require(!patch::matchesMusicSeekPrologue(truncated),
            "truncated buffer fails prologue check");
}

void testProfileAndConfig()
{
    const auto profiles = domain::knownProfiles();
    require(!profiles.empty(), "at least one game profile is defined");
    require(profiles[0].wwiseMusicSeekRva() == 0x0152C560u,
            "di3-gold profile exposes CAkMusicPBI seek RVA 0x152C560");
    require(profiles[0].wwiseMusicSeekCallerRva() == 0x015745F2u,
            "di3-gold profile exposes seek return site RVA 0x15745F2");

    const auto defaults = domain::Config::parse("", "crabe.toml");
    require(defaults.has_value() && defaults->fixMusicStreams(),
            "[audio].fix_music_streams defaults to true");
    require(defaults->value("audio.fix_music_streams") == "true",
            "Config::value exposes audio.fix_music_streams default");

    const auto disabled = domain::Config::parse("[audio]\nfix_music_streams = false\n", "crabe.toml");
    require(disabled.has_value() && !disabled->fixMusicStreams(),
            "[audio].fix_music_streams can be disabled");
    require(disabled->value("audio.fix_music_streams") == "false",
            "Config::value reflects disabled audio.fix_music_streams");
    require(disabled->getIgnoredKeys().empty(),
            "[audio].fix_music_streams is a known key");

    const auto typo = domain::Config::parse("[audio]\nfix_music_stream = false\n", "crabe.toml");
    require(typo.has_value() && typo->fixMusicStreams(),
            "typo in [audio] leaves fix_music_streams at default true");
    require(typo->getIgnoredKeys().size() == 1,
            "typo in [audio] is reported as an ignored key");

    const auto generated = domain::Config::parse(domain::buildDefaultConfigText(), "crabe.toml");
    require(generated.has_value() && generated->fixMusicStreams(),
            "generated default crabe.toml enables fix_music_streams");
    require(generated->getIgnoredKeys().empty(),
            "generated default crabe.toml contains no unknown keys");
}

} // namespace

int main()
{
    testCallerMatcher();
    testPrologueMatcher();
    testProfileAndConfig();

    std::cout << "[OK] test_wwise_music: " << g_checks << " checks passed." << std::endl;
    return 0;
}
