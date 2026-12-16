#pragma once

#include <Teller/Units/Number.hpp>

namespace Teller {
// 制限解除の指定
struct NoLimit {
  // ゲッターとの比較用
  template <Number T>
  [[nodiscard]] friend constexpr bool operator==(NoLimit, T value) noexcept {
    return value == 0;
  }
};

inline constexpr NoLimit noLimit{};
} // namespace Teller
