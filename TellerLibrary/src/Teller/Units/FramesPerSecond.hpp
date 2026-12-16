#pragma once

#include <Teller/Units/Literals.hpp>

#include <concepts>
#include <limits>

namespace Teller {
// 整数のみ
class FramesPerSecond {
public:
  constexpr FramesPerSecond(int value) noexcept : value_(value) {}

  template <typename T>
    requires std::floating_point<T> || std::same_as<T, bool>
  FramesPerSecond(T) = delete;

  [[nodiscard]] constexpr int value() const noexcept { return value_; }

private:
  int value_;
};

namespace literals {
consteval FramesPerSecond operator""_fps(unsigned long long value) {
  // Windows.hのマクロ対策
  if (value == 0 || value > static_cast<unsigned long long>(
                                (std::numeric_limits<int>::max)())) {
    throw "FramesPerSecond out of range"; // コンパイルエラー用
  }
  return FramesPerSecond(static_cast<int>(value));
}
} // namespace literals
} // namespace Teller
