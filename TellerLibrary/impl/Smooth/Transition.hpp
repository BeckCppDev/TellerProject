#pragma once

#include <Teller/Smooth/Easing.hpp>
#include <Teller/Units/Time.hpp>

#include <cstdint>
#include <functional>

namespace Teller::Internal {
// .smooth()の対象の値1つ
class Transition {
public:
  struct Handlers {
    std::function<double()> read;
    std::function<void(double)> apply;
    std::function<bool()> canSmooth; // falseなら即時反映
    // 空なら線形補間(outBackのprogressは0〜1の範囲外あり)
    std::function<double(double from, double to, double progress)> mix = {};
    std::function<bool()> isPaused = {}; // 空なら常に進行
  };

  explicit Transition(Handlers handlers);
  ~Transition();

  // アドレスの登録あり
  Transition(const Transition &) = delete;
  Transition &operator=(const Transition &) = delete;
  Transition(Transition &&) = delete;
  Transition &operator=(Transition &&) = delete;

  void setNow(double target);

  // LoopCtrlが必要
  void smooth(double target, Seconds time, Easing easing);

  void cancel(); // 値は維持

  // 値のコピー後に限る
  void follow(const Transition &source);

  // 変化中は目標値
  [[nodiscard]] double destination() const;

  void advance(); // 1周期分

private:
  Handlers handlers_;

  bool hasTarget_ = false; // to_の有効性
  bool running_ = false;
  double from_ = 0.0;
  double to_ = 0.0;
  Easing easing_ = Easing::linear;
  std::int64_t totalTicks_ = 0;
  std::int64_t elapsedTicks_ = 0;
  double lastRead_ = 0.0; // 外部からの変更の検出用

  // 作成順の連結リスト
  Transition *previous_ = nullptr;
  Transition *next_ = nullptr;

  friend void advanceTransitions();
};

void advanceTransitions();
} // namespace Teller::Internal
