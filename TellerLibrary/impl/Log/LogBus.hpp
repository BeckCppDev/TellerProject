#pragma once

// LoopCtrlとWindowからLogのウインドウを動かす入口

#include <SDL3/SDL.h>

namespace Teller
{
  class Window;
}

namespace Teller::Internal
{
  // processEvents()が通知ごとに最初に呼ぶ
  // Logのウインドウ宛てなら処理してtrueを返す
  [[nodiscard]] bool deliverLogEvent(const SDL_Event& event);

  // LoopCtrl::update()だけが呼ぶ
  void renderLogs();

  // Windowが消える前に呼ぶ
  void disconnectLogs(const Window* window);
}
