#include <Teller/Audio/SpeedChange.hpp>

#include <utility>

namespace Teller
{
  SpeedChange::SpeedChange(std::vector<Internal::Transition*> transitions, std::vector<bool*> keepPitchFlags, double target)
    : Change(std::move(transitions), target)
    , keepPitchFlags_(std::move(keepPitchFlags))
  {
  }

  // 速度の値と同じく、.smooth()が何も変えなかったときは切り替えない
  SpeedChange::~SpeedChange()
  {
    if (isRejected())
    {
      return;
    }
    for (bool* flag : keepPitchFlags_)
    {
      *flag = keepPitch_;
    }
  }

  Change& SpeedChange::keepPitch()
  {
    keepPitch_ = true;
    return *this;
  }
}
