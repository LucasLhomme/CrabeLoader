/*
** CrabeLoader
** File description:
** Unit tests for the CRT _purecall watcher prologue matcher, frame formatter, and config flag.
** Runs offline against patch_purecall_watch.hpp, game_profile.cpp, and config.cpp with no game.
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
#include "infrastructure/patch/patch_purecall_watch.hpp"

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

void writeLeU32(std::array<std::uint8_t, 25>& bytes, std::size_t offset, std::uint32_t value)
{
    bytes[offset] = static_cast<std::uint8_t>(value & 0xFFu);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFFu);
    bytes[offset + 2] = static_cast<std::uint8_t>((value >> 16) & 0xFFu);
    bytes[offset + 3] = static_cast<std::uint8_t>((value >> 24) & 0xFFu);
}

void testFormatPureCallFrame()
{
    constexpr std::uintptr_t kBase = 0x00400000u;
    constexpr std::size_t kSize = 0x0209B000u;

    require(patch::formatPureCallFrame(kBase, kBase, kSize) == "module+0x0",
            "module base address formats as module+0x0");
    require(patch::formatPureCallFrame(kBase + 0x00227538u, kBase, kSize) == "module+0x227538",
            "address inside module formats as module+RVA");
    require(patch::formatPureCallFrame(kBase + kSize - 1u, kBase, kSize) == "module+0x209AFFF",
            "last byte inside module image formats as module+RVA");

    require(patch::formatPureCallFrame(kBase - 1u, kBase, kSize) == "0x003FFFFF",
            "address below module base formats as raw hex");
    require(patch::formatPureCallFrame(kBase + kSize, kBase, kSize) == "0x0249B000",
            "address at module end (exclusive) formats as raw hex");
    require(patch::formatPureCallFrame(0x77123456u, kBase, kSize) == "0x77123456",
            "external DLL address formats as raw hex");
    require(patch::formatPureCallFrame(kBase + 0x10u, 0u, kSize) == "0x00400010",
            "zero module base formats as raw hex");
    require(patch::formatPureCallFrame(kBase + 0x10u, kBase, 0u) == "0x00400010",
            "zero module size formats as raw hex");
}

void testPrologueMatcher()
{
    require(patch::matchesPureCallPrologue(patch::kPureCallPrologue),
            "exact verified prologue matches without base check");
    require(patch::matchesPureCallPrologue(patch::kPureCallPrologue, 0x00400000u),
            "exact verified prologue matches preferred base 0x00400000");
    require(!patch::matchesPureCallPrologue(patch::kPureCallPrologue, 0x01100000u),
            "unrelocated operands fail check under non-preferred base");

    auto relocated = patch::kPureCallPrologue;
    constexpr std::uintptr_t kRelocBase = 0x01100000u;
    writeLeU32(relocated, 2, static_cast<std::uint32_t>(kRelocBase + patch::kPureCallHandlerPtrRva));
    writeLeU32(relocated, 8, static_cast<std::uint32_t>(kRelocBase + patch::kPureCallDecodePointerIatRva));
    require(patch::matchesPureCallPrologue(relocated, kRelocBase),
            "ASLR-relocated operands match their runtime base");
    require(patch::matchesPureCallPrologue(relocated),
            "ASLR-relocated bytes still match masked opcode sequence");

    auto modified = patch::kPureCallPrologue;
    modified[0] = 0x90;
    require(!patch::matchesPureCallPrologue(modified),
            "modified opcode byte fails prologue check");

    modified = patch::kPureCallPrologue;
    modified.back() = 0xFF;
    require(!patch::matchesPureCallPrologue(modified),
            "modified trailing relative call byte fails prologue check");

    const std::array<std::uint8_t, 12> truncated{};
    require(!patch::matchesPureCallPrologue(truncated),
            "truncated buffer fails prologue check");
}

void testProfileAndConfig()
{
    const auto profiles = domain::knownProfiles();
    require(!profiles.empty(), "at least one game profile is defined");
    require(profiles[0].pureCallRva() == 0x00EB9B85u,
            "di3-gold profile exposes CRT _purecall RVA 0xEB9B85");

    const auto defaults = domain::Config::parse("", "crabe.toml");
    require(defaults.has_value() && defaults->watchPureCall(),
            "[fixes].watch_purecall defaults to true");
    require(defaults->value("fixes.watch_purecall") == "true",
            "Config::value exposes fixes.watch_purecall default");

    const auto disabled = domain::Config::parse("[fixes]\nwatch_purecall = false\n", "crabe.toml");
    require(disabled.has_value() && !disabled->watchPureCall(),
            "[fixes].watch_purecall can be disabled");
    require(disabled->value("fixes.watch_purecall") == "false",
            "Config::value reflects disabled fixes.watch_purecall");
    require(disabled->getIgnoredKeys().empty(),
            "[fixes].watch_purecall is a known key");

    const auto typo = domain::Config::parse("[fixes]\nwatch_purecal = false\n", "crabe.toml");
    require(typo.has_value() && typo->watchPureCall(),
            "typo in [fixes] leaves watch_purecall at default true");
    require(typo->getIgnoredKeys().size() == 1,
            "typo in [fixes] is reported as an ignored key");

    const auto generated = domain::Config::parse(domain::buildDefaultConfigText(), "crabe.toml");
    require(generated.has_value() && generated->watchPureCall(),
            "generated default crabe.toml enables watch_purecall");
    require(generated->getIgnoredKeys().empty(),
            "generated default crabe.toml contains no unknown keys");
}

} // namespace

int main()
{
    testFormatPureCallFrame();
    testPrologueMatcher();
    testProfileAndConfig();

    std::cout << "[OK] test_purecall_watch: " << g_checks << " checks passed." << std::endl;
    return 0;
}
