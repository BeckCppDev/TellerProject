#include <Smooth/Transition.hpp>

#include <Loop/ClockInternal.hpp>

#include <utility>

namespace Teller::Internal {
namespace {
// 作成順の連結リスト
// 初期化順と破棄順の対策
constinit Transition *first = nullptr;
constinit Transition *last = nullptr;

// std::powは使用禁止(TAS)
double ease(Easing easing, double t) {
  switch (easing) {
  case Easing::outCubic: {
    const double u = 1.0 - t;
    return 1.0 - u * u * u;
  }
  case Easing::inOutCubic: {
    if (t < 0.5) {
      return 4.0 * t * t * t;
    }
    const double u = -2.0 * t + 2.0;
    return 1.0 - u * u * u / 2.0;
  }
  case Easing::inCubic: {
    return t * t * t;
  }
  case Easing::outBack: {
    constexpr double overshoot = 1.70158;
    const double u = t - 1.0;
    return 1.0 + (overshoot + 1.0) * u * u * u + overshoot * u * u;
  }
  case Easing::linear:
  default: {
    return t;
  }
  }
}

std::int64_t toTicks(Seconds time) {
  const double ticks = time.value() * static_cast<double>(clockFps());
  if (ticks <= 0.0) {
    return 0;
  }
  constexpr double maxTicks = 0x1.0p62; // int64の範囲内
  if (ticks >= maxTicks) {
    return static_cast<std::int64_t>(maxTicks);
  }
  return static_cast<std::int64_t>(ticks + 0.5);
}
} // namespace

Transition::Transition(Handlers handlers) : handlers_(std::move(handlers)) {
  previous_ = last;
  (last == nullptr ? first : last->next_) = this;
  last = this;
}

Transition::~Transition() {
  (previous_ == nullptr ? first : previous_->next_) = next_;
  (next_ == nullptr ? last : next_->previous_) = previous_;
}

void Transition::setNow(double target) {
  cancel();
  handlers_.apply(target);
}

void Transition::smooth(double target, Seconds time, Easing easing) {
  const std::int64_t ticks = toTicks(time);
  if (ticks <= 0 || !handlers_.canSmooth()) {
    setNow(target);
    return;
  }

  // 同じ目標なら継続(完了後にずれていれば再開)
  if (hasTarget_ && to_ == target) {
    if (running_) {
      return;
    }
    if (handlers_.read() == target) {
      return;
    }
  }

  hasTarget_ = true;
  running_ = true;
  from_ = handlers_.read();
  lastRead_ = from_;
  to_ = target;
  easing_ = easing;
  totalTicks_ = ticks;
  elapsedTicks_ = 0;
}

void Transition::cancel() {
  hasTarget_ = false;
  running_ = false;
}

void Transition::follow(const Transition &source) {
  hasTarget_ = source.hasTarget_;
  running_ = source.running_;
  from_ = source.from_;
  to_ = source.to_;
  easing_ = source.easing_;
  totalTicks_ = source.totalTicks_;
  elapsedTicks_ = source.elapsedTicks_;

  lastRead_ = handlers_.read(); // 外部からの変更の誤検出防止
}

double Transition::destination() const {
  return running_ ? to_ : handlers_.read();
}

void Transition::advance() {
  if (!running_ || (handlers_.isPaused && handlers_.isPaused())) {
    return;
  }

  // 外部からの変更時は現在値から再計算
  const double now = handlers_.read();
  if (now != lastRead_) {
    from_ = now;
    totalTicks_ -= elapsedTicks_;
    elapsedTicks_ = 0;
  }

  ++elapsedTicks_;
  if (elapsedTicks_ >= totalTicks_) {
    running_ = false;
    handlers_.apply(to_);
    return;
  }

  const double t =
      static_cast<double>(elapsedTicks_) / static_cast<double>(totalTicks_);
  const double progress = ease(easing_, t);
  if (handlers_.mix) {
    handlers_.apply(handlers_.mix(from_, to_, progress));
  } else {
    handlers_.apply(from_ + (to_ - from_) * progress);
  }
  // OSによる補正の反映
  lastRead_ = handlers_.read();
}

void advanceTransitions() {
  for (Transition *transition = first; transition != nullptr;
       transition = transition->next_) {
    transition->advance();
  }
}
} // namespace Teller::Internal
