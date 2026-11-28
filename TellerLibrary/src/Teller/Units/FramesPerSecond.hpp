#pragma once

#include <Teller/Units/Literals.hpp>

#include <concepts>
#include <limits>

// Windows.hのマクロに書き換えられることを防ぐため、maxに括弧を付けること

namespace Teller
{
  // 1秒あたりの処理や描画の回数
  // 単位のない整数はfpsとして扱う
  // 時間を周期の回数から求めるので整数に限る
  class FramesPerSecond
  {
  public:
    constexpr FramesPerSecond(int value) noexcept
      : value_(value)
    {
    }

    // 小数とboolは受け付けない
    template <typename T>
      requires std::floating_point<T> || std::same_as<T, bool>
    FramesPerSecond(T) = delete;

    [[nodiscard]] constexpr int value() const noexcept
    {
      return value_;
    }

  private:
    int value_;
  };

  // 整数に限るので小数のリテラルは用意しない
  namespace literals
  {
    consteval FramesPerSecond operator""_fps(unsigned long long value)
    {
      if (value == 0 || value > static_cast<unsigned long long>((std::numeric_limits<int>::max)()))
      {
        // constevalの中で到達するとコンパイルエラーになる
        throw "FramesPerSecond out of range";
      }
      return FramesPerSecond(static_cast<int>(value));
    }
  }
}
