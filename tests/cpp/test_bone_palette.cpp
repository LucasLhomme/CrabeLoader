/*
** CrabeLoader
** File description:
** Unit tests for DXBC checksum calculation, bone-palette widening, and [render] config parsing.
** Runs offline against patch_bone_palette.cpp and config.cpp with no game process required.
**
** Authors: @LucasLhomme
*/

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "domain/runtime/config.hpp"
#include "infrastructure/patch/patch_bone_palette.hpp"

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

void appendU32LE(std::vector<std::uint8_t>& buffer, std::uint32_t value)
{
    std::array<std::uint8_t, 4> bytes{};
    std::memcpy(bytes.data(), &value, sizeof(value));
    buffer.insert(buffer.end(), bytes.begin(), bytes.end());
}

std::uint32_t readU32LE(const std::uint8_t* ptr)
{
    std::uint32_t value = 0;
    std::memcpy(&value, ptr, sizeof(value));
    return value;
}

std::vector<std::uint8_t> makeSyntheticDxbc(const std::vector<std::uint32_t>& bodyWords)
{
    std::vector<std::uint8_t> buffer;
    buffer.reserve(patch::kDxbcHeaderSize + (bodyWords.size() * 4));
    buffer.push_back('D');
    buffer.push_back('X');
    buffer.push_back('B');
    buffer.push_back('C');
    buffer.resize(patch::kDxbcHeaderSize, 0);
    for (const std::uint32_t word : bodyWords)
        appendU32LE(buffer, word);
    return buffer;
}

void testInvalidAndUnmatchedInputs()
{
    require(patch::widenBonePaletteDxbc(nullptr, 0).empty(),
            "null bytecode returns empty");
    require(patch::widenBonePaletteDxbc(nullptr, 64).empty(),
            "null bytecode with non-zero length returns empty");

    const std::vector<std::uint8_t> shortBuf = {'D', 'X', 'B', 'C', 1, 2, 3, 4};
    require(patch::widenBonePaletteDxbc(shortBuf.data(), shortBuf.size()).empty(),
            "truncated DXBC header returns empty");

    std::vector<std::uint8_t> nonDxbc = makeSyntheticDxbc({
        0x04000859u, 0x00208E46u, 4u, 400u,
    });
    nonDxbc[0] = 'X';
    require(patch::widenBonePaletteDxbc(nonDxbc.data(), nonDxbc.size()).empty(),
            "non-DXBC input returns empty even when pattern bytes appear");

    const std::vector<std::uint8_t> dxbcNoMatch = makeSyntheticDxbc({
        0x04000859u, 0x00208E46u, 3u, 400u, // cb3 instead of cb4
        0x04000859u, 0x00208E46u, 4u, 256u, // cb4[256] instead of cb4[400]
        0x0100003Eu,                        // ret
    });
    require(patch::widenBonePaletteDxbc(dxbcNoMatch.data(), dxbcNoMatch.size()).empty(),
            "DXBC without cb4[400] returns empty");
}

void testWideningAndChecksum()
{
    std::vector<std::uint8_t> input = makeSyntheticDxbc({
        0x00000001u,
        0x00000002u,
        0x04000859u, 0x00208E46u, 4u, 400u,
        0x0100003Eu,
    });

    const std::vector<std::uint8_t> widened =
        patch::widenBonePaletteDxbc(input.data(), input.size());
    require(!widened.empty(), "synthetic DXBC with cb4[400] is rewritten");
    require(widened.size() == input.size(), "widened DXBC preserves bytecode length");

    // Verify declaration operand rewritten from 400 to 1024 while neighboring words remain intact.
    const std::size_t patternOffset = patch::kDxbcHeaderSize + 8;
    require(readU32LE(widened.data() + patch::kDxbcHeaderSize) == 0x00000001u,
            "preceding word preserved");
    require(readU32LE(widened.data() + patternOffset) == 0x04000859u,
            "dcl_constantbuffer opcode preserved");
    require(readU32LE(widened.data() + patternOffset + 4) == 0x00208E46u,
            "operand token preserved");
    require(readU32LE(widened.data() + patternOffset + 8) == 4u,
            "constant buffer slot 4 preserved");
    require(readU32LE(widened.data() + patternOffset + 12) == 1024u,
            "cb4 size rewritten from 400 to 1024");
    require(readU32LE(widened.data() + patternOffset + 16) == 0x0100003Eu,
            "trailing word preserved");

    // Verify non-zero checksum matches computeDxbcChecksum.
    std::array<std::uint8_t, patch::kDxbcChecksumSize> expected{};
    patch::computeDxbcChecksum(widened.data(), widened.size(), expected.data());
    bool anyNonZero = false;
    for (const std::uint8_t byte : expected) {
        if (byte != 0)
            anyNonZero = true;
    }
    require(anyNonZero, "recomputed DXBC checksum is non-zero");
    require(std::memcmp(widened.data() + patch::kDxbcChecksumOffset,
                        expected.data(), expected.size()) == 0,
            "widened DXBC stores exact recomputed checksum at offset 4");

    // Verify idempotency.
    const std::vector<std::uint8_t> secondPass =
        patch::widenBonePaletteDxbc(widened.data(), widened.size());
    require(secondPass.empty(), "widening an already-widened DXBC returns empty");
}

void testChecksumPaddingBranches()
{
    std::array<std::uint8_t, patch::kDxbcChecksumSize> shortOut{};
    shortOut.fill(0xAAu);
    patch::computeDxbcChecksum(nullptr, 10, shortOut.data());
    bool allZero = true;
    for (const std::uint8_t byte : shortOut) {
        if (byte != 0)
            allZero = false;
    }
    require(allZero, "computeDxbcChecksum zeros output on null or short input");

    // Exercise both remainder < 56 and remainder >= 56 padding paths and determinism.
    const std::vector<std::uint32_t> shortBody(4, 0x12345678u);   // rem = 16 (< 56)
    const std::vector<std::uint32_t> longBody(15, 0x9ABCDEF0u);   // rem = 60 (>= 56)
    const std::vector<std::uint32_t> exactBody(16, 0x0F1E2D3Cu);  // rem = 0

    for (const auto* body : {&shortBody, &longBody, &exactBody}) {
        const auto buf = makeSyntheticDxbc(*body);
        std::array<std::uint8_t, patch::kDxbcChecksumSize> first{};
        std::array<std::uint8_t, patch::kDxbcChecksumSize> second{};
        patch::computeDxbcChecksum(buf.data(), buf.size(), first.data());
        patch::computeDxbcChecksum(buf.data(), buf.size(), second.data());
        require(first == second, "DXBC checksum is deterministic across padding branches");
    }
}

void testConfigParsing()
{
    const auto defaults = domain::Config::parse("", "crabe.toml");
    require(defaults.has_value() && defaults->fixBonePalette(),
            "[render].fix_bone_palette defaults to true");
    require(defaults->value("render.fix_bone_palette") == "true",
            "Config::value exposes render.fix_bone_palette default");

    const auto disabled =
        domain::Config::parse("[render]\nfix_bone_palette = false\n", "crabe.toml");
    require(disabled.has_value() && !disabled->fixBonePalette(),
            "[render].fix_bone_palette can be set to false");
    require(disabled->value("render.fix_bone_palette") == "false",
            "Config::value reflects disabled render.fix_bone_palette");
    require(disabled->getIgnoredKeys().empty(),
            "[render].fix_bone_palette is a known key");

    const auto typo =
        domain::Config::parse("[render]\nfix_bone_palete = false\n", "crabe.toml");
    require(typo.has_value() && typo->fixBonePalette(),
            "typo in [render] keeps fix_bone_palette default true");
    require(typo->getIgnoredKeys().size() == 1,
            "typo in [render] is reported as an ignored key");

    const auto generated = domain::Config::parse(domain::buildDefaultConfigText(), "crabe.toml");
    require(generated.has_value() && generated->fixBonePalette(),
            "generated default crabe.toml enables fix_bone_palette");
    require(generated->getIgnoredKeys().empty(),
            "generated default crabe.toml contains no unknown keys");
}

} // namespace

int main()
{
    testInvalidAndUnmatchedInputs();
    testWideningAndChecksum();
    testChecksumPaddingBranches();
    testConfigParsing();

    std::cout << "[OK] test_bone_palette: " << g_checks << " checks passed." << std::endl;
    return 0;
}
