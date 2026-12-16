#include <Teller/Audio/SpeedChange.hpp>

#include <utility>

namespace Teller {
SpeedChange::SpeedChange(std::vector<Internal::Transition *> transitions,
                         std::vector<bool *> keepPitchFlags, double target)
    : Change(std::move(transitions), target),
      keepPitchFlags_(std::move(keepPitchFlags)) {}

SpeedChange::~SpeedChange() {
  if (isRejected()) { // .smooth()の失敗
    return;
  }
  for (bool *flag : keepPitchFlags_) {
    *flag = keepPitch_;
  }
}

Change &SpeedChange::keepPitch() {
  keepPitch_ = true;
  return *this;
}
} // namespace Teller
