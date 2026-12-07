#pragma once

// Dear ImGuiでLogのウインドウを作って描く
// TELLER_LOG_ENABLEDがtrueのビルドだけで呼ぶ

#include <Log/LogState.hpp>

#include <SDL3/SDL.h>

namespace Teller::Internal
{
  // 失敗したときは作りかけのものを片付けてfalseを返す
  [[nodiscard]] bool openLogWindow(LogState& state);

  // linesは残す
  void closeLogWindow(LogState& state);

  // fontBytes、fontHeightRatio、textSizeを反映する
  // 開いていないときは何もしない
  void applyLogFont(LogState& state);

  // つなぎ先に渡したキーを全て離す
  void releaseForwardedKeys(LogState& state);

  void handleLogWindowEvent(LogState& state, const SDL_Event& event);

  // 呼ぶ側でlogMutex()を取る
  void renderLogWindow(LogState& state);
}
