#include <Smooth/Transition.hpp>

#include <Loop/ClockInternal.hpp>

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace Teller::Internal
{
  namespace
  {
    // グローバルなWindowの初期化から使われるため、関数内の静的変数にする
    // グローバルのImageのデストラクタからも呼ばれるので、破棄順に左右されないよう解放しない
    std::vector<Transition*>& registry()
    {
      static auto* transitions = new std::vector<Transition*>;
      return *transitions;
    }

    // 時間の割合tを進んだ距離の割合に変える
    // 環境による計算結果の差でTASの再現性が崩れないよう、std::powは使用禁止
    double ease(Easing easing, double t)
    {
      switch (easing)
      {
        case Easing::outCubic:
        {
          const double u = 1.0 - t;
          return 1.0 - u * u * u;
        }
        case Easing::inOutCubic:
        {
          if (t < 0.5)
          {
            return 4.0 * t * t * t;
          }
          const double u = -2.0 * t + 2.0;
          return 1.0 - u * u * u / 2.0;
        }
        case Easing::inCubic:
        {
          return t * t * t;
        }
        case Easing::outBack:
        {
          constexpr double overshoot = 1.70158;
          const double u = t - 1.0;
          return 1.0 + (overshoot + 1.0) * u * u * u + overshoot * u * u;
        }
        case Easing::linear:
        default:
        {
          return t;
        }
      }
    }

    // 端数は四捨五入する
    std::int64_t toTicks(Seconds time)
    {
      const double ticks = time.value() * static_cast<double>(clockFps());
      if (ticks <= 0.0)
      {
        return 0;
      }
      // int64に収まらない長さは端に寄せる
      constexpr double maxTicks = 0x1.0p62;
      if (ticks >= maxTicks)
      {
        return static_cast<std::int64_t>(maxTicks);
      }
      return static_cast<std::int64_t>(ticks + 0.5);
    }
  }

  Transition::Transition(Handlers handlers)
    : handlers_(std::move(handlers))
  {
    registry().push_back(this);
  }

  Transition::~Transition()
  {
    std::vector<Transition*>& transitions = registry();
    transitions.erase(std::remove(transitions.begin(), transitions.end(), this), transitions.end());
  }

  void Transition::setNow(double target)
  {
    cancel();
    handlers_.apply(target);
  }

  void Transition::smooth(double target, Seconds time, Easing easing)
  {
    const std::int64_t ticks = toTicks(time);
    if (ticks <= 0 || !handlers_.canSmooth())
    {
      setNow(target);
      return;
    }

    // 同じ目標なら変化を続ける
    if (hasTarget_ && to_ == target)
    {
      if (running_)
      {
        return;
      }
      if (handlers_.read() == target)
      {
        return;
      }
      // 完了後に値がずれていたらやり直す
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

  void Transition::cancel()
  {
    hasTarget_ = false;
    running_ = false;
  }

  void Transition::follow(const Transition& source)
  {
    hasTarget_ = source.hasTarget_;
    running_ = source.running_;
    from_ = source.from_;
    to_ = source.to_;
    easing_ = source.easing_;
    totalTicks_ = source.totalTicks_;
    elapsedTicks_ = source.elapsedTicks_;

    // 次のadvance()で外からの変更とみなされないようにする
    lastRead_ = handlers_.read();
  }

  double Transition::destination() const
  {
    return running_ ? to_ : handlers_.read();
  }

  void Transition::advance()
  {
    if (!running_)
    {
      return;
    }

    // プレイヤーがウインドウを動かしたときなど、外から値が変わったら今の値から残りの周期で向かい直す
    const double now = handlers_.read();
    if (now != lastRead_)
    {
      from_ = now;
      totalTicks_ -= elapsedTicks_;
      elapsedTicks_ = 0;
    }

    ++elapsedTicks_;
    if (elapsedTicks_ >= totalTicks_)
    {
      // 計算の誤差を残さないよう最後は目標の値ちょうどにする
      running_ = false;
      handlers_.apply(to_);
      return;
    }

    const double t = static_cast<double>(elapsedTicks_) / static_cast<double>(totalTicks_);
    const double progress = ease(easing_, t);
    if (handlers_.mix)
    {
      handlers_.apply(handlers_.mix(from_, to_, progress));
    }
    else
    {
      handlers_.apply(from_ + (to_ - from_) * progress);
    }
    // OSが値を直すことがあるので、反映した値ではなく読み直した値を覚える
    lastRead_ = handlers_.read();
  }

  void advanceTransitions()
  {
    // apply中に一覧が変わっても壊れないよう添え字で回す
    std::vector<Transition*>& transitions = registry();
    for (std::size_t index = 0; index < transitions.size(); ++index)
    {
      transitions[index]->advance();
    }
  }
}
