#include <Teller/Smooth/Change.hpp>

#include <Loop/ClockInternal.hpp>
#include <Smooth/Transition.hpp>

#include <SDL3/SDL.h>

#include <cmath>
#include <utility>

namespace Teller
{
  Change::Change(Internal::Transition& transition, double target)
    : transitions_{ &transition }
    , target_(target)
  {
  }

  Change::Change(std::vector<Internal::Transition*> transitions, double target)
    : transitions_(std::move(transitions))
    , target_(target)
  {
  }

  Change::~Change()
  {
    if (smoothed_)
    {
      return;
    }
    for (Internal::Transition* transition : transitions_)
    {
      transition->setNow(target_);
    }
  }

  void Change::smooth(Seconds time, Easing easing)
  {
    // 弾いたときも文の終わりで反映させない
    smoothed_ = true;

    // 無限大は終わらない変化になるので弾く
    if (!std::isfinite(time.value()) || time.value() < 0.0)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Change: smooth() needs a time of 0 or more, but %g was given, so nothing is changed", time.value());
      }
#endif
      rejected_ = true;
      return;
    }

    // LoopCtrlがないと変化が進まない
    if (!Internal::isClockActive())
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Change: smooth() needs a LoopCtrl, but there is none, so nothing is changed");
      }
#endif
      rejected_ = true;
      return;
    }

    // それぞれの今の値から向かう
    for (Internal::Transition* transition : transitions_)
    {
      transition->smooth(target_, time, easing);
    }
  }

  void Change::smooth(Seconds time, int easingId)
  {
    // Easingに種類を足したら上限も変える
    constexpr int lastId = static_cast<int>(Easing::outBack);
    if (easingId < 0 || easingId > lastId)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Change: easing %d does not exist, so linear is used", easingId);
      }
#endif
      easingId = static_cast<int>(Easing::linear);
    }
    smooth(time, static_cast<Easing>(easingId));
  }

  // 時間0の.smooth()と同じ扱いにして、警告の出し方もそろえる
  void Change::smooth(Instant)
  {
    smooth(Seconds(0), Easing::linear);
  }
}
