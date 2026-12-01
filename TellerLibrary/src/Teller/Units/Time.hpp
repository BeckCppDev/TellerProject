#pragma once

#include <Teller/Units/Literals.hpp>
#include <Teller/Units/Number.hpp>

#include <cstdint>
#include <limits>

// Windows.hのマクロに書き換えられることを防ぐため、maxに括弧を付けること

// SecondsとMillisecondsは互いに相手から作れるので同じヘッダーに置く

namespace Teller
{
  class Milliseconds;

  // 時間の長さ
  // 単位のない数値は秒として扱い、小数も受け付ける
  class Seconds
  {
  public:
    template <Number T>
    constexpr Seconds(T value) noexcept
      : value_(static_cast<double>(value))
    {
    }

    // Millisecondsの中身を使うので、定義はMillisecondsの後に置く
    constexpr Seconds(const Milliseconds& milliseconds) noexcept;

    [[nodiscard]] constexpr double value() const noexcept
    {
      return value_;
    }

    // -1_secは1_secに-を付けた式になる
    [[nodiscard]] constexpr Seconds operator-() const noexcept
    {
      return Seconds(-value_);
    }

  private:
    double value_;
  };

  // 時間の長さ
  // 単位のない数値はミリ秒として扱い、小数も受け付ける
  class Milliseconds
  {
  public:
    template <Number T>
    constexpr Milliseconds(T value) noexcept
      : value_(static_cast<double>(value))
    {
    }

    constexpr Milliseconds(const Seconds& seconds) noexcept
      : value_(seconds.value() * 1000.0)
    {
    }

    [[nodiscard]] constexpr double value() const noexcept
    {
      return value_;
    }

    [[nodiscard]] constexpr Milliseconds operator-() const noexcept
    {
      return Milliseconds(-value_);
    }

  private:
    double value_;
  };

  constexpr Seconds::Seconds(const Milliseconds& milliseconds) noexcept
    : value_(milliseconds.value() / 1000.0)
  {
  }

  // リテラルはマイクロ秒にして64ビットの整数に収まる長さまでに限る
  namespace literals
  {
    consteval Seconds operator""_sec(unsigned long long value)
    {
      if (value > static_cast<unsigned long long>((std::numeric_limits<std::int64_t>::max)() / 1'000'000))
      {
        // constevalの中で到達するとコンパイルエラーになる
        throw "Seconds out of range";
      }
      return Seconds(value);
    }

    // 小数のリテラル
    consteval Seconds operator""_sec(long double value)
    {
      if (value > static_cast<long double>((std::numeric_limits<std::int64_t>::max)()) / 1'000'000.0L)
      {
        throw "Seconds out of range";
      }
      return Seconds(static_cast<double>(value));
    }

    consteval Milliseconds operator""_ms(unsigned long long value)
    {
      if (value > static_cast<unsigned long long>((std::numeric_limits<std::int64_t>::max)() / 1'000))
      {
        throw "Milliseconds out of range";
      }
      return Milliseconds(value);
    }

    // 小数のリテラル
    consteval Milliseconds operator""_ms(long double value)
    {
      if (value > static_cast<long double>((std::numeric_limits<std::int64_t>::max)()) / 1'000.0L)
      {
        throw "Milliseconds out of range";
      }
      return Milliseconds(static_cast<double>(value));
    }
  }
}
