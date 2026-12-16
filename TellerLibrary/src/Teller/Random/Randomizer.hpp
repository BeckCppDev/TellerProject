#pragma once

#include <Teller/Units/Number.hpp>

#include <array>
#include <concepts>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace Teller {
// 乱数生成器(コピー後は独立)
class Randomizer {
public:
  Randomizer() = default;
  virtual ~Randomizer() = default;

  Randomizer(const Randomizer &) = default;
  Randomizer &operator=(const Randomizer &) = default;

  // 両端を含む(型が異なる場合はdouble)
  template <Number Lower, Number Upper>
  [[nodiscard]] std::conditional_t<std::same_as<Lower, Upper>, Lower, double>
  random(Lower lower, Upper upper) {
    // 符号混在の防止
    static_assert(std::same_as<Lower, Upper> || std::floating_point<Lower> ||
                      std::floating_point<Upper>,
                  "Teller::Randomizer: random() needs the same integer type");

    if constexpr (!std::same_as<Lower, Upper>) {
      return random(static_cast<double>(lower), static_cast<double>(upper));
    } else {
      using T = Lower;
      if (upper < lower) {
        std::swap(lower, upper);
      }

      if constexpr (std::integral<T>) {
        // オーバーフロー対策
        using Unsigned = std::make_unsigned_t<T>;
        const auto width = static_cast<Unsigned>(static_cast<Unsigned>(upper) -
                                                 static_cast<Unsigned>(lower));
        if (width == 0) {
          return lower;
        }
        const auto offset = static_cast<Unsigned>(nextUpTo(width));
        return static_cast<T>(
            static_cast<Unsigned>(static_cast<Unsigned>(lower) + offset));
      } else {
        const T result =
            lower +
            static_cast<T>(static_cast<double>(upper - lower) * nextUnit());
        return result > upper ? upper : result; // 丸め誤差対策
      }
    }
  }

  [[nodiscard]] virtual bool chance(double percent);

  // boolの誤渡し防止
  template <std::same_as<bool> T> bool chance(T) = delete;

  virtual void setSeed(int seed);

  // 未設定ならOSから取得
  [[nodiscard]] virtual int getSeed() const;

private:
  // 未設定時のシード値の取得
  void prepare() const;
  [[nodiscard]] std::uint64_t nextUpTo(std::uint64_t maximum); // 0〜maximum
  [[nodiscard]] double nextUnit(); // 0.0〜1.0(両端を含む)

  mutable std::array<std::uint64_t, 4> state_{};
  mutable int seed_ = 0;
  mutable bool hasSeed_ = false;
};
} // namespace Teller
