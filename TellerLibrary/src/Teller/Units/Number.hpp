#pragma once

#include <concepts>

namespace Teller
{
  // 単位の型が受け付ける単位のない数値
  // boolは数値のつもりで渡すことがないので除く
  template <typename T>
  concept Number = (std::integral<T> || std::floating_point<T>) && (!std::same_as<T, bool>);
}
