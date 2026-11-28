#pragma once

#include <Teller/Units/Number.hpp>

#include <array>
#include <concepts>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace Teller
{
  // 乱数の並び1つ
  // インスタンスごとに別々の並びとシード値を持つ
  // コピーすると、その時点の続きを別々に持つ
  class Randomizer
  {
  public:
    // シード値は最初に使ったときに決める
    Randomizer() = default;
    virtual ~Randomizer() = default;

    Randomizer(const Randomizer&) = default;
    Randomizer& operator=(const Randomizer&) = default;

    // lower以上upper以下の値を返す
    // 片方が小数ならdoubleを返し、整数どうしは同じ型に限る
    // lowerとupperが逆のときは入れ替える
    template <Number Lower, Number Upper>
    [[nodiscard]] std::conditional_t<std::same_as<Lower, Upper>, Lower, double> random(Lower lower, Upper upper)
    {
      // 符号のある型とない型を混ぜると負の数が大きな数に化けるため
      static_assert(std::same_as<Lower, Upper> || std::floating_point<Lower> || std::floating_point<Upper>,
        "Teller::Randomizer::random() needs two integers of the same type");

      if constexpr (!std::same_as<Lower, Upper>)
      {
        return random(static_cast<double>(lower), static_cast<double>(upper));
      }
      else
      {
        using T = Lower;
        if (upper < lower)
        {
          std::swap(lower, upper);
        }

        if constexpr (std::integral<T>)
        {
          // 負の数を含む範囲でも幅を正しく求めるため、符号なしの型で計算する
          using Unsigned = std::make_unsigned_t<T>;
          const auto width = static_cast<Unsigned>(static_cast<Unsigned>(upper) - static_cast<Unsigned>(lower));
          if (width == 0)
          {
            return lower;
          }
          const auto offset = static_cast<Unsigned>(nextUpTo(width));
          return static_cast<T>(static_cast<Unsigned>(static_cast<Unsigned>(lower) + offset));
        }
        else
        {
          const T result = lower + static_cast<T>(static_cast<double>(upper - lower) * nextUnit());
          // 丸めの誤差で上の端を超えないようにする
          return result > upper ? upper : result;
        }
      }
    }

    // percentの確率でtrueを返す
    // 0〜100の外の値は、近いほうの端として扱う
    // percentによらず乱数を1つ進める
    [[nodiscard]] virtual bool chance(double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    bool chance(T) = delete;

    // 同じ値を設定すると、その後は同じ並びになる
    virtual void setSeed(int seed);

    // 設定していないときはOSから決めた値を返し、setSeed()に渡せば同じ並びを最初から出せる
    [[nodiscard]] virtual int getSeed() const;

  private:
    // シード値を設定していなければOSから決める
    void prepare() const;

    // 0以上maximum以下の整数を返す
    [[nodiscard]] std::uint64_t nextUpTo(std::uint64_t maximum);

    // 0.0以上1.0以下の小数を返す
    [[nodiscard]] double nextUnit();

    // xoshiro256**の状態
    mutable std::array<std::uint64_t, 4> state_{};
    mutable int seed_ = 0;
    mutable bool hasSeed_ = false;
  };
}
