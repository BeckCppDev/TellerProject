#pragma once

#include <cstdint>

namespace Teller {
class LoopCtrl;
}

namespace Teller::Internal {
[[nodiscard]] int clockFps(); // LoopCtrlの作成前は30
[[nodiscard]] bool isClockActive();
[[nodiscard]] std::uint64_t clockFrames(); // update()の回数

// callerは呼び出し元の関数名
void requireLoopCtrl(const char *caller);

void requestQuit();

// 最初のupdate()の前に限る
// 周期は1以上であること
struct LoopAccess {
  static void setCycle(LoopCtrl &loop, int logic, int display);
};

// logicTick回目の処理に対応する最初の描画番号
// 番号は0から
[[nodiscard]] std::uint64_t firstDisplayFrame(int logicFps, int displayFps,
                                              std::uint64_t logicTick);

// 描画番号に対応する補間の割合
[[nodiscard]] double displayAlpha(int logicFps, int displayFps,
                                  std::uint64_t logicTick,
                                  std::uint64_t displayFrame);
} // namespace Teller::Internal
