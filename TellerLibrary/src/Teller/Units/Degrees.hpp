#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

namespace Teller
{
  // 角度
  // 時計回りが正
  // 単位のない数値は度として扱い、小数も受け付ける
  class Degrees
  {
  public:
    template <Number T>
    constexpr Degrees(T value) noexcept
      : value_(static_cast<double>(value))
    {
    }

    [[nodiscard]] constexpr double value() const noexcept
    {
      return value_;
    }

    // -90_degは90_degに-を付けた式になる
    [[nodiscard]] constexpr Degrees operator-() const noexcept
    {
      return Degrees(-value_);
    }

  private:
    double value_;
  };

  namespace literals
  {
    consteval Degrees operator""_deg(unsigned long long value)
    {
      return Degrees(value);
    }

    // 小数のリテラル
    consteval Degrees operator""_deg(long double value)
    {
      return Degrees(static_cast<double>(value));
    }
  }
}
