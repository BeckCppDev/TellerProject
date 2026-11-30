#pragma once

#include <Teller/Units/Number.hpp>

namespace Teller
{
  // .smooth()やFont::setSpeed()に渡すと、時間をかけずにすぐ反映する
  // すぐ反映するときのゲッターは0を返すので、0と等しいものとして比べる
  struct Instant
  {
    // 引数を入れ替えた比較と、等しくないかの比較はC++20の書き換えで作られる
    template <Number T>
    [[nodiscard]] friend constexpr bool operator==(Instant, T value) noexcept
    {
      return value == 0;
    }
  };

  inline constexpr Instant instant{};
}
