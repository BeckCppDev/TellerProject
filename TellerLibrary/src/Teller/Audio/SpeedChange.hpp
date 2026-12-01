#pragma once

#include <Teller/Smooth/Change.hpp>

#include <vector>

namespace Teller
{
  // AudioとChannelのsetSpeed()が返す変更の指示
  // 何も付けなければ、速度と一緒にピッチも変わる
  class SpeedChange : public Change
  {
  public:
    // ライブラリの内部で使う
    // keepPitchFlagsは、速度を変えるものごとの、ピッチを保つかを表す変数
    SpeedChange(std::vector<Internal::Transition*> transitions, std::vector<bool*> keepPitchFlags, double target);

    ~SpeedChange();

    // ピッチを保ったまま速度だけを変える
    // .smooth()は何も返さないので、その前に付ける
    Change& keepPitch();

  private:
    std::vector<bool*> keepPitchFlags_;
    bool keepPitch_ = false;
  };
}
