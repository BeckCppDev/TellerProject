#pragma once

#include <Teller/Units/Number.hpp>

namespace Teller
{
  // 制限を外せるセッターに渡すと制限を外す
  // 制限がないときのゲッターは0を返すので、0と等しいものとして比べる
  struct NoLimit
  {
    // 引数を入れ替えた比較と、等しくないかの比較はC++20の書き換えで作られる
    template <Number T>
    [[nodiscard]] friend constexpr bool operator==(NoLimit, T value) noexcept
    {
      return value == 0;
    }
  };

  inline constexpr NoLimit noLimit{};
}
