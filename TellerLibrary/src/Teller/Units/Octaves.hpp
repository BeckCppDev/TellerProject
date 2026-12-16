#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

namespace Teller {
// 音の高さの差
class Octaves {
public:
  template <Number T>
  constexpr Octaves(T value) noexcept : value_(static_cast<double>(value)) {}

  [[nodiscard]] constexpr double value() const noexcept { return value_; }

  [[nodiscard]] constexpr Octaves operator-() const noexcept {
    return Octaves(-value_);
  }

private:
  double value_;
};

namespace literals {
consteval Octaves operator""_oct(unsigned long long value) {
  return Octaves(value);
}

consteval Octaves operator""_oct(long double value) {
  return Octaves(static_cast<double>(value));
}
} // namespace literals
} // namespace Teller
