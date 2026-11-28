#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

namespace Teller
{
  // 1秒あたりの文字数
  // 単位のない数値はlpsとして扱い、小数も受け付ける
  class LettersPerSecond
  {
  public:
    template <Number T>
    constexpr LettersPerSecond(T value) noexcept
      : value_(static_cast<double>(value))
    {
    }

    [[nodiscard]] constexpr double value() const noexcept
    {
      return value_;
    }

  private:
    double value_;
  };

  namespace literals
  {
    consteval LettersPerSecond operator""_lps(unsigned long long value)
    {
      return LettersPerSecond(value);
    }

    // 小数のリテラル
    consteval LettersPerSecond operator""_lps(long double value)
    {
      return LettersPerSecond(static_cast<double>(value));
    }
  }
}
