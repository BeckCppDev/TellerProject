#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

#include <limits>

namespace Teller {
class Pixels {
public:
  template <Number T>
  constexpr Pixels(T value) noexcept : value_(static_cast<double>(value)) {}

  [[nodiscard]] constexpr double value() const noexcept { return value_; }

  [[nodiscard]] constexpr Pixels operator-() const noexcept {
    return Pixels(-value_);
  }

private:
  double value_;
};

namespace literals {
consteval Pixels operator""_px(unsigned long long value) {
  // Windows.hのマクロ対策
  if (value >
      static_cast<unsigned long long>((std::numeric_limits<int>::max)())) {
    throw "Pixels out of range"; // コンパイルエラー用
  }
  return Pixels(value);
}

consteval Pixels operator""_px(long double value) {
  if (value > static_cast<long double>((std::numeric_limits<int>::max)())) {
    throw "Pixels out of range";
  }
  return Pixels(static_cast<double>(value));
}
} // namespace literals
} // namespace Teller
