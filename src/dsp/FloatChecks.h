#pragma once

#include <bit>
#include <cstdint>

namespace racso
{
// NaN / Inf tests that survive /fp:fast. Under /fp:fast the compiler may assume that no value is
// NaN or Inf and fold std::isfinite / std::isnan (or comparisons such as x != x) to constants, so
// these look at the exponent bits instead: all ones means Inf or NaN.
constexpr bool isFiniteBits(float v) noexcept
{
    return (std::bit_cast<std::uint32_t>(v) & 0x7f800000u) != 0x7f800000u;
}

constexpr bool isFiniteBits(double v) noexcept
{
    return (std::bit_cast<std::uint64_t>(v) & 0x7ff0000000000000ull) != 0x7ff0000000000000ull;
}
} // namespace racso
