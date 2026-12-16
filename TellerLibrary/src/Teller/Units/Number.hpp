#pragma once

#include <concepts>

namespace Teller {
// 単位の型に渡せる数値
template <typename T>
concept Number =
    (std::integral<T> || std::floating_point<T>) && (!std::same_as<T, bool>);
} // namespace Teller
