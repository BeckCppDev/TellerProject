#pragma once

namespace Teller {
// LoopCtrl::update()で更新
struct ButtonState {
  bool click = false; // 押した直後の1周期
  bool press = false;
  bool release = false; // 離した直後の1周期
  bool toggle = false;  // clickごとに反転
};
} // namespace Teller
