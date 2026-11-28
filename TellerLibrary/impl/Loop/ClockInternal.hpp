#pragma once

// LoopCtrlの時計と有無を読む入口

#include <cstdint>

namespace Teller::Internal
{
  // LoopCtrlを作る前は30を返す
  [[nodiscard]] int clockFps();

  // LoopCtrlがあるときはtrue
  [[nodiscard]] bool isClockActive();

  // LoopCtrl::update()を呼んだ回数
  [[nodiscard]] std::uint64_t clockFrames();

  // LoopCtrlがないときは、エラーの窓を出してプログラムを止める
  // callerはエラーの文の先頭に入れる関数の名前
  void requireLoopCtrl(const char* caller);

  // LoopCtrl::quit()と同じく終了を予約する
  void requestQuit();
}
