#pragma once

#include <Teller/Smooth/Easing.hpp>
#include <Teller/Units/Instant.hpp>
#include <Teller/Units/Time.hpp>

#include <vector>

namespace Teller {
namespace Internal {
class Transition;
}

// セッターの戻り値
// .smooth()なしなら文末で反映
class Change {
public:
  // 内部用
  Change(Internal::Transition &transition, double target);
  Change(std::vector<Internal::Transition *> transitions, double target);

  ~Change();

  Change(const Change &) = delete;
  Change &operator=(const Change &) = delete;
  Change(Change &&) = delete;
  Change &operator=(Change &&) = delete;

  // 同じ目標での連続呼び出し可
  void smooth(Seconds time, Easing easing = Easing::linear);
  void smooth(Seconds time, int easingId); // 範囲外はlinear
  void smooth(Instant);

protected:
  // .smooth()の失敗
  [[nodiscard]] bool isRejected() const noexcept { return rejected_; }

private:
  std::vector<Internal::Transition *> transitions_;
  double target_;
  bool smoothed_ = false;
  bool rejected_ = false;
};
} // namespace Teller
