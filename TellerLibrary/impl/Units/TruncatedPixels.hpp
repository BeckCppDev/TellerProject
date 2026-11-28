#pragma once

#include <Teller/Units/Pixels.hpp>

#include <limits>

// Windows.hのマクロに書き換えられることを防ぐため、maxとminに括弧を付けること

namespace Teller::Internal
{
  // 小数が意味を持たない所で使う整数のpx
  // 0の方向へ切り捨て、intに収まらない値は端に寄せ、NaNは0にする
  [[nodiscard]] constexpr int truncatedPx(Pixels length) noexcept
  {
    const double px = length.value();
    // NaNは自分自身と等しくない
    if (px != px)
    {
      return 0;
    }
    if (px >= static_cast<double>((std::numeric_limits<int>::max)()))
    {
      return (std::numeric_limits<int>::max)();
    }
    if (px <= static_cast<double>((std::numeric_limits<int>::min)()))
    {
      return (std::numeric_limits<int>::min)();
    }
    return static_cast<int>(px);
  }
}
