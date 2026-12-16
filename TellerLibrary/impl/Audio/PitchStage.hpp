#pragma once

#include <array>
#include <memory>
#include <vector>

namespace Teller::Internal {
class PitchShifter;

// 再生1つ分の高さの変更(ミッド/サイド処理)
// delayFrames分の遅延あり
class PitchStage {
public:
  static constexpr int delayFrames = 4096;

  PitchStage();
  ~PitchStage();

  PitchStage(const PitchStage &) = delete;
  PitchStage &operator=(const PitchStage &) = delete;

  // 左右交互のステレオ
  // 入力と同期: compensation / 即時反映: pitch
  void process(const float *in, float *out, int frames, double pitch,
               double compensation);

  void reset();

private:
  void endFrame(double factor);

  // 結果はshifted_
  void shiftFrame(double factor, int at);

  // 左右ごとの入力履歴
  std::array<std::vector<float>, 2> history_;
  std::vector<double> compensations_;         // history_に対応する倍率
  std::array<std::vector<float>, 2> shifted_; // 変更後の音

  // 初回使用時に作成
  std::unique_ptr<PitchShifter> mid_;
  std::unique_ptr<PitchShifter> side_;
  std::vector<float> midFrame_;
  std::vector<float> sideFrame_;
  std::vector<float> midShifted_;
  std::vector<float> sideShifted_;

  int writeAt_;          // history_の書き込み位置
  bool running_ = false; // 高さの変更中
  double mix_ = 0.0;     // 変更後の音の割合
  double mixTarget_ = 0.0;
};
} // namespace Teller::Internal
