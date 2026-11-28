#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

#include <limits>

// Windows.hのマクロに書き換えられることを防ぐため、maxに括弧を付けること

namespace Teller
{
  // 画面上の長さ
  // 単位のない数値はpxとして扱い、小数も受け付ける
  class Pixels
  {
  public:
    template <Number T>
    constexpr Pixels(T value) noexcept
      : value_(static_cast<double>(value))
    {
    }

    [[nodiscard]] constexpr double value() const noexcept
    {
      return value_;
    }

    // -16_pxは16_pxに-を付けた式になる
    [[nodiscard]] constexpr Pixels operator-() const noexcept
    {
      return Pixels(-value_);
    }

  private:
    double value_;
  };

  namespace literals
  {
    consteval Pixels operator""_px(unsigned long long value)
    {
      if (value > static_cast<unsigned long long>((std::numeric_limits<int>::max)()))
      {
        // constevalの中で到達するとコンパイルエラーになる
        throw "Pixels out of range";
      }
      return Pixels(value);
    }

    // 小数のリテラル
    consteval Pixels operator""_px(long double value)
    {
      if (value > static_cast<long double>((std::numeric_limits<int>::max)()))
      {
        throw "Pixels out of range";
      }
      return Pixels(static_cast<double>(value));
    }
  }
}
