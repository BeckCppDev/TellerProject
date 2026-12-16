#pragma once

#include <Teller/Units/Number.hpp>

namespace Teller {
// 即時反映の指定
struct Instant {
  // ゲッターとの比較用
  template <Number T>
  [[nodiscard]] friend constexpr bool operator==(Instant, T value) noexcept {
    return value == 0;
  }
};

inline constexpr Instant instant{};
} // namespace Teller
