#pragma once

#include <Teller/Input/ButtonState.hpp>
#include <Teller/Input/Input.hpp>

#include <vector>

namespace Teller {
class Window;
}

namespace Teller::Internal {
// 前回のcommit()以降の入力
struct ButtonRecord {
  bool heldByDevice = false;
  bool heldByProgram = false;

  bool forwarded = false;       // heldByDeviceの転送元がLog
  bool calledByProgram = false; // セッターの呼び出しあり

  bool clicked = false;
  bool released = false;
  bool toggleFlipped = false; // clickが奇数回ならtrue

  [[nodiscard]] bool isHeld() const { return heldByDevice || heldByProgram; }
};

struct InputState {
  InputState(const Window &window, int buttonCount);
  ~InputState();

  InputState(const InputState &) = delete;
  InputState &operator=(const InputState &) = delete;

  void pressByDevice(int button, bool fromLog = false);
  void releaseByDevice(int button);
  void releaseAllByDevice();

  void pressByProgram(int button); // 解放はcommit()

  void commit();

  // 未確定の反転は維持
  void resetToggle();

  [[nodiscard]] ButtonState read(int button) const;

  const Window *window; // Windowの破棄後はnullptr

  // 添え字はボタンの番号
  std::vector<ButtonRecord> records;
  std::vector<ButtonState> states;

  bool forwardedReleased = false; // 転送されたボタンの解放
  bool forwarded = false;         // 確定後の値
};
} // namespace Teller::Internal
