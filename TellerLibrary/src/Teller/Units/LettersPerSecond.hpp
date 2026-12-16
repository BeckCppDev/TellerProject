#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

namespace Teller {
class LettersPerSecond {
public:
  template <Number T>
  constexpr LettersPerSecond(T value) noexcept
      : value_(static_cast<double>(value)) {}

  [[nodiscard]] constexpr double value() const noexcept { return value_; }

private:
  double value_;
};

namespace literals {
consteval LettersPerSecond operator""_lps(unsigned long long value) {
  return LettersPerSecond(value);
}

consteval LettersPerSecond operator""_lps(long double value) {
  return LettersPerSecond(static_cast<double>(value));
}
} // namespace literals
} // namespace Teller
