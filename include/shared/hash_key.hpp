/*
** CrabeLoader
** File description:
** Provides constexpr Bob Jenkins lookup2 string hashing for engine keys and table lookups.
** hashKey folds ASCII uppercase to lowercase to match case-insensitive engine key conventions.
** Pure header-only utility with no runtime state, allocations, or platform dependencies.
**
** Authors: @LucasLhomme
*/

#ifndef CRABELOADER_SHARED_HASH_KEY_HPP_
#define CRABELOADER_SHARED_HASH_KEY_HPP_

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace crabe::shared {

namespace detail {

inline constexpr std::uint32_t kLookup2GoldenRatio = 0x9E3779B9u;

constexpr void lookup2Mix(std::uint32_t& a, std::uint32_t& b, std::uint32_t& c) noexcept
{
    a -= b; a -= c; a ^= (c >> 13);
    b -= c; b -= a; b ^= (a << 8);
    c -= a; c -= b; c ^= (b >> 13);
    a -= b; a -= c; a ^= (c >> 12);
    b -= c; b -= a; b ^= (a << 16);
    c -= a; c -= b; c ^= (b >> 5);
    a -= b; a -= c; a ^= (c >> 3);
    b -= c; b -= a; b ^= (a << 10);
    c -= a; c -= b; c ^= (b >> 15);
}

constexpr std::uint32_t readKeyByte(char ch, bool foldCase) noexcept
{
    auto byte = static_cast<unsigned char>(ch);
    if (foldCase && byte >= static_cast<unsigned char>('A') && byte <= static_cast<unsigned char>('Z')) {
        byte = static_cast<unsigned char>(byte + (static_cast<unsigned char>('a') - static_cast<unsigned char>('A')));
    }
    return static_cast<std::uint32_t>(byte);
}

constexpr std::uint32_t lookup2Impl(std::string_view key, std::uint32_t initval, bool foldCase) noexcept
{
    std::uint32_t a = kLookup2GoldenRatio;
    std::uint32_t b = kLookup2GoldenRatio;
    std::uint32_t c = initval;

    const std::size_t totalLength = key.size();
    std::size_t remaining = totalLength;
    std::size_t offset = 0;

    while (remaining >= 12) {
        a += readKeyByte(key[offset + 0], foldCase)
           | (readKeyByte(key[offset + 1], foldCase) << 8)
           | (readKeyByte(key[offset + 2], foldCase) << 16)
           | (readKeyByte(key[offset + 3], foldCase) << 24);
        b += readKeyByte(key[offset + 4], foldCase)
           | (readKeyByte(key[offset + 5], foldCase) << 8)
           | (readKeyByte(key[offset + 6], foldCase) << 16)
           | (readKeyByte(key[offset + 7], foldCase) << 24);
        c += readKeyByte(key[offset + 8], foldCase)
           | (readKeyByte(key[offset + 9], foldCase) << 8)
           | (readKeyByte(key[offset + 10], foldCase) << 16)
           | (readKeyByte(key[offset + 11], foldCase) << 24);
        lookup2Mix(a, b, c);
        offset += 12;
        remaining -= 12;
    }

    c += static_cast<std::uint32_t>(totalLength);
    switch (remaining) {
        case 11: c += readKeyByte(key[offset + 10], foldCase) << 24; [[fallthrough]];
        case 10: c += readKeyByte(key[offset + 9], foldCase) << 16;  [[fallthrough]];
        case 9:  c += readKeyByte(key[offset + 8], foldCase) << 8;   [[fallthrough]];
        case 8:  b += readKeyByte(key[offset + 7], foldCase) << 24;  [[fallthrough]];
        case 7:  b += readKeyByte(key[offset + 6], foldCase) << 16;  [[fallthrough]];
        case 6:  b += readKeyByte(key[offset + 5], foldCase) << 8;   [[fallthrough]];
        case 5:  b += readKeyByte(key[offset + 4], foldCase);        [[fallthrough]];
        case 4:  a += readKeyByte(key[offset + 3], foldCase) << 24;  [[fallthrough]];
        case 3:  a += readKeyByte(key[offset + 2], foldCase) << 16;  [[fallthrough]];
        case 2:  a += readKeyByte(key[offset + 1], foldCase) << 8;   [[fallthrough]];
        case 1:  a += readKeyByte(key[offset + 0], foldCase);        break;
        default: break;
    }

    lookup2Mix(a, b, c);
    return c;
}

} // namespace detail

/// Computes a case-insensitive 32-bit Jenkins lookup2 hash (ASCII A-Z folded to a-z).
[[nodiscard]] constexpr std::uint32_t hashKey(std::string_view key,
                                                std::uint32_t initval = 0u) noexcept
{
    return detail::lookup2Impl(key, initval, true);
}

/// Computes an exact (case-sensitive) 32-bit Jenkins lookup2 hash over the raw bytes of key.
[[nodiscard]] constexpr std::uint32_t hashKeyExact(std::string_view key,
                                                     std::uint32_t initval = 0u) noexcept
{
    return detail::lookup2Impl(key, initval, false);
}

} // namespace crabe::shared

#endif /* !CRABELOADER_SHARED_HASH_KEY_HPP_ */
