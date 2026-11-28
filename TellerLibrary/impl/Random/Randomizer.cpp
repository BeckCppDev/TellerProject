#include <Teller/Random/Randomizer.hpp>

#include <SDL3/SDL.h>

#include <bit>
#include <cstdint>
#include <limits>
#include <random>

// 標準ライブラリの分布はコンパイラごとに結果が違うので、TASの再現性のため全て自前で行う

namespace Teller::Internal
{
  namespace
  {
    // xoshiro256**の状態
    using Generator = std::array<std::uint64_t, 4>;

    // SplitMix64
    std::uint64_t nextSeedWord(std::uint64_t& seed)
    {
      seed += 0x9E3779B97F4A7C15ULL;
      std::uint64_t word = seed;
      word = (word ^ (word >> 30)) * 0xBF58476D1CE4E5B9ULL;
      word = (word ^ (word >> 27)) * 0x94D049BB133111EBULL;
      return word ^ (word >> 31);
    }

    std::uint64_t nextWord(Generator& state)
    {
      const std::uint64_t result = std::rotl(state[1] * 5, 7) * 9;
      const std::uint64_t shifted = state[1] << 17;
      state[2] ^= state[0];
      state[3] ^= state[1];
      state[1] ^= state[2];
      state[0] ^= state[3];
      state[2] ^= shifted;
      state[3] = std::rotl(state[3], 45);
      return result;
    }

    void applySeed(Generator& state, int seed)
    {
      std::uint64_t word = static_cast<std::uint64_t>(seed);
      for (std::uint64_t& part : state)
      {
        part = nextSeedWord(word);
      }
    }

    // OSから来る値はここを通す
    // TASの再生時に記録した値へ差し替える箇所
    int readOsSeed()
    {
      std::random_device device;
      return static_cast<int>(static_cast<std::uint32_t>(device()));
    }

    // doubleの精度に合わせて上位53ビットを使う
    std::uint64_t nextMantissa(Generator& state)
    {
      return nextWord(state) >> 11;
    }
  }
}

namespace Teller
{
  void Randomizer::prepare() const
  {
    if (hasSeed_)
    {
      return;
    }
    seed_ = Internal::readOsSeed();
    hasSeed_ = true;
    Internal::applySeed(state_, seed_);
  }

  bool Randomizer::chance(double percent)
  {
    if (percent < 0.0 || percent > 100.0)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Randomizer: chance() takes 0 to 100, but %g was given, so the nearest end is used", percent);
      }
#endif
      percent = percent < 0.0 ? 0.0 : 100.0;
    }

    prepare();
    // 確率の値で以後の並びが変わらないよう、0%と100%でも乱数を1つ進める
    // 100%で必ずtrueになるよう1.0が出ない値を使う
    const double unit = static_cast<double>(Internal::nextMantissa(state_)) * 0x1.0p-53;
    return unit < percent / 100.0;
  }

  void Randomizer::setSeed(int seed)
  {
    seed_ = seed;
    hasSeed_ = true;
    Internal::applySeed(state_, seed);
  }

  int Randomizer::getSeed() const
  {
    prepare();
    return seed_;
  }

  std::uint64_t Randomizer::nextUpTo(std::uint64_t maximum)
  {
    prepare();

    // 全範囲のときは候補の数が64ビットに収まらない
    if (maximum == (std::numeric_limits<std::uint64_t>::max)())
    {
      return Internal::nextWord(state_);
    }

    // 余りの偏りを防ぐため、端数の分は引き直す
    const std::uint64_t range = maximum + 1;
    const std::uint64_t threshold = (0 - range) % range;
    for (;;)
    {
      const std::uint64_t word = Internal::nextWord(state_);
      if (word >= threshold)
      {
        return word % range;
      }
    }
  }

  double Randomizer::nextUnit()
  {
    prepare();
    // 最大値で割ることで1.0も出るようにする
    constexpr double maximum = 0x1.0p53 - 1.0;
    return static_cast<double>(Internal::nextMantissa(state_)) / maximum;
  }
}
