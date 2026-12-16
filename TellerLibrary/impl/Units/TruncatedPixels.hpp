#pragma once

#include <Teller/Units/Pixels.hpp>

#include <limits>

namespace Teller::Internal {
// 範囲外: 端の値 / NaN: 0
[[nodiscard]] constexpr int truncatedPx(Pixels length) noexcept {
  const double px = length.value();
  if (px != px) { // NaN
    return 0;
  }
  // Windows.hのマクロ対策
  if (px >= static_cast<double>((std::numeric_limits<int>::max)())) {
    return (std::numeric_limits<int>::max)();
  }
  if (px <= static_cast<double>((std::numeric_limits<int>::min)())) {
    return (std::numeric_limits<int>::min)();
  }
  return static_cast<int>(px);
}
} // namespace Teller::Internal
