#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

namespace Teller {
// 時計回りが正
class Degrees {
public:
  template <Number T>
  constexpr Degrees(T value) noexcept : value_(static_cast<double>(value)) {}

  [[nodiscard]] constexpr double value() const noexcept { return value_; }

  [[nodiscard]] constexpr Degrees operator-() const noexcept {
    return Degrees(-value_);
  }

private:
  double value_;
};

namespace literals {
consteval Degrees operator""_deg(unsigned long long value) {
  return Degrees(value);
}

consteval Degrees operator""_deg(long double value) {
  return Degrees(static_cast<double>(value));
}
} // namespace literals
} // namespace Teller
