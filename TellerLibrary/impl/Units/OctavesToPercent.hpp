#pragma once

#include <Teller/Units/Octaves.hpp>

#include <cmath>

namespace Teller::Internal
{
  // オクターブを高さの%に換算する
  // getPitch()が返す値がどの環境でも同じになるよう、std::powやstd::exp2は使わず
  // 結果が1通りに決まる平方根、掛け算、ldexpだけで2の累乗を求める
  [[nodiscard]] inline double percentOf(Octaves octaves)
  {
    const double value = octaves.value();

    // NaNはそのまま返し、受け取る側の範囲の確認で弾く
    if (value != value)
    {
      return value;
    }

    // ldexpの指数がintに収まるよう、どの範囲にも入らない大きさは先に決める
    constexpr double huge = 100000.0;
    if (value >= huge)
    {
      return HUGE_VAL;
    }
    if (value <= -huge)
    {
      return 0.0;
    }

    // 整数の部分はldexpで、端数は2の平方根を繰り返し求めて掛ける
    const double whole = std::floor(value);
    double fraction = value - whole;
    double result = 100.0;
    double root = 2.0;
    while (fraction > 0.0)
    {
      root = std::sqrt(root);
      if (root == 1.0)
      {
        break;
      }
      fraction *= 2.0;
      if (fraction >= 1.0)
      {
        result *= root;
        fraction -= 1.0;
      }
    }
    return std::ldexp(result, static_cast<int>(whole));
  }
}
