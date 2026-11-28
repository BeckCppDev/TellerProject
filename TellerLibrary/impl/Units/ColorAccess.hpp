#pragma once

#include <Teller/Units/Color.hpp>

#include <cstdint>

namespace Teller::Internal
{
  // Colorと0xRRGGBBの数値を相互に変換する
  struct ColorAccess
  {
    [[nodiscard]] static constexpr Color fromRgb(std::uint32_t rgb) noexcept
    {
      return Color(Color::RgbTag{}, rgb);
    }

    [[nodiscard]] static constexpr std::uint32_t toRgb(const Color& color) noexcept
    {
      return color.rgb_;
    }
  };
}
