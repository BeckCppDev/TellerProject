#pragma once

#include <Teller/Units/Octaves.hpp>

#include <cmath>

namespace Teller::Internal {
// std::powとstd::exp2は使用禁止(TAS)
[[nodiscard]] inline double percentOf(Octaves octaves) {
  const double value = octaves.value();

  if (value != value) { // NaN
    return value;
  }

  constexpr double huge = 100000.0; // intの範囲内
  if (value >= huge) {
    return HUGE_VAL;
  }
  if (value <= -huge) {
    return 0.0;
  }

  // 整数部: ldexp / 端数: 2の平方根の積
  const double whole = std::floor(value);
  double fraction = value - whole;
  double result = 100.0;
  double root = 2.0;
  while (fraction > 0.0) {
    root = std::sqrt(root);
    if (root == 1.0) {
      break;
    }
    fraction *= 2.0;
    if (fraction >= 1.0) {
      result *= root;
      fraction -= 1.0;
    }
  }
  return std::ldexp(result, static_cast<int>(whole));
}
} // namespace Teller::Internal
