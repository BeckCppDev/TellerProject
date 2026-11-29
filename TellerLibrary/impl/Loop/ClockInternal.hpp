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

  // 処理の周期のlogicTick回目の間に描く、最初の描画の周期の番号
  // どちらの周期も基準の時刻から0で数える
  [[nodiscard]] std::uint64_t firstDisplayFrame(int logicFps, int displayFps, std::uint64_t logicTick);

  // 処理の周期のlogicTick回目の間に、描画の周期のdisplayFrame回目を描くときの補間の割合
  // 割り切れない組み合わせでも均等に並ぶ
  [[nodiscard]] double displayAlpha(int logicFps, int displayFps, std::uint64_t logicTick, std::uint64_t displayFrame);
}
