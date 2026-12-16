#pragma once

#include <Teller/Smooth/Change.hpp>

#include <vector>

namespace Teller {
// setSpeed()の戻り値
class SpeedChange : public Change {
public:
  // 内部用
  SpeedChange(std::vector<Internal::Transition *> transitions,
              std::vector<bool *> keepPitchFlags, double target);

  ~SpeedChange();

  // .smooth()より前に指定
  Change &keepPitch();

private:
  std::vector<bool *> keepPitchFlags_;
  bool keepPitch_ = false;
};
} // namespace Teller
