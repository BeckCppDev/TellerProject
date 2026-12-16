#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

#include <cstdint>
#include <limits>

namespace Teller {
class Milliseconds;

class Seconds {
public:
  template <Number T>
  constexpr Seconds(T value) noexcept : value_(static_cast<double>(value)) {}

  constexpr Seconds(const Milliseconds &milliseconds) noexcept;

  [[nodiscard]] constexpr double value() const noexcept { return value_; }

  [[nodiscard]] constexpr Seconds operator-() const noexcept {
    return Seconds(-value_);
  }

private:
  double value_;
};

class Milliseconds {
public:
  template <Number T>
  constexpr Milliseconds(T value) noexcept
      : value_(static_cast<double>(value)) {}

  constexpr Milliseconds(const Seconds &seconds) noexcept
      : value_(seconds.value() * 1000.0) {}

  [[nodiscard]] constexpr double value() const noexcept { return value_; }

  [[nodiscard]] constexpr Milliseconds operator-() const noexcept {
    return Milliseconds(-value_);
  }

private:
  double value_;
};

constexpr Seconds::Seconds(const Milliseconds &milliseconds) noexcept
    : value_(milliseconds.value() / 1000.0) {}

// 上限はマイクロ秒でint64に収まる値
namespace literals {
consteval Seconds operator""_sec(unsigned long long value) {
  // Windows.hのマクロ対策
  if (value > static_cast<unsigned long long>(
                  (std::numeric_limits<std::int64_t>::max)() / 1'000'000)) {
    throw "Seconds out of range"; // コンパイルエラー用
  }
  return Seconds(value);
}

consteval Seconds operator""_sec(long double value) {
  if (value >
      static_cast<long double>((std::numeric_limits<std::int64_t>::max)()) /
          1'000'000.0L) {
    throw "Seconds out of range";
  }
  return Seconds(static_cast<double>(value));
}

consteval Milliseconds operator""_ms(unsigned long long value) {
  if (value > static_cast<unsigned long long>(
                  (std::numeric_limits<std::int64_t>::max)() / 1'000)) {
    throw "Milliseconds out of range";
  }
  return Milliseconds(value);
}

consteval Milliseconds operator""_ms(long double value) {
  if (value >
      static_cast<long double>((std::numeric_limits<std::int64_t>::max)()) /
          1'000.0L) {
    throw "Milliseconds out of range";
  }
  return Milliseconds(static_cast<double>(value));
}
} // namespace literals
} // namespace Teller
