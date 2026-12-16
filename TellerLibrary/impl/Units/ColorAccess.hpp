#pragma once

#include <Teller/Units/Color.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Teller::Internal {
// Colorと0xRRGGBBの変換
struct ColorAccess {
  [[nodiscard]] static constexpr Color fromRgb(std::uint32_t rgb) noexcept {
    return Color(Color::RgbTag{}, rgb);
  }

  [[nodiscard]] static constexpr std::uint32_t
  toRgb(const Color &color) noexcept {
    return color.rgb_;
  }
};

// 0xRRGGBBの補間
[[nodiscard]] inline double mixRgb(double from, double to, double progress) {
  const auto fromRgb = static_cast<std::uint32_t>(from);
  const auto toRgb = static_cast<std::uint32_t>(to);
  std::uint32_t mixed = 0;
  for (int shift = 16; shift >= 0; shift -= 8) { // 赤・緑・青の順
    const double start = static_cast<double>((fromRgb >> shift) & 0xFFu);
    const double end = static_cast<double>((toRgb >> shift) & 0xFFu);
    // outBackの範囲外対策
    const long channel =
        std::clamp(std::lround(start + (end - start) * progress), 0L, 255L);
    mixed |= static_cast<std::uint32_t>(channel) << shift;
  }
  return static_cast<double>(mixed);
}
} // namespace Teller::Internal
