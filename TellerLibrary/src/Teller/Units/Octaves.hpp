#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

namespace Teller
{
  // 音の高さの差をオクターブで表したもの
  // 1オクターブ上げると高さは2倍になる
  // 受け付けるのはAudioとChannelのsetPitch()だけで、%に換算して使う
  class Octaves
  {
  public:
    template <Number T>
    constexpr Octaves(T value) noexcept
      : value_(static_cast<double>(value))
    {
    }

    [[nodiscard]] constexpr double value() const noexcept
    {
      return value_;
    }

    // -1_octは1_octに-を付けた式になる
    [[nodiscard]] constexpr Octaves operator-() const noexcept
    {
      return Octaves(-value_);
    }

  private:
    double value_;
  };

  namespace literals
  {
    consteval Octaves operator""_oct(unsigned long long value)
    {
      return Octaves(value);
    }

    // 小数のリテラル
    consteval Octaves operator""_oct(long double value)
    {
      return Octaves(static_cast<double>(value));
    }
  }
}
