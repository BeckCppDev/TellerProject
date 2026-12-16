#pragma once

#include <Audio/RealFft.hpp>

#include <complex>
#include <vector>

namespace Teller::Internal {
// 1チャンネル分の位相ボコーダー
class PitchShifter {
public:
  // frameSizeは2の累乗かつoversamplingの倍数
  PitchShifter(int frameSize, int oversampling);

  void reset();

  // 入力: frameSize個 / 出力: frameSize/oversampling個
  void processFrame(double factor, const float *frame, float *out);

private:
  struct Peak {
    int target;                   // 移動先のビン
    int offset;                   // 移動量
    std::complex<float> rotation; // 位相ロック用の回転
    int bin;                      // 入力のビン
  };

  // ビン単位
  [[nodiscard]] double frequencyOf(int bin) const;

  [[nodiscard]] std::complex<float> scaled(int bin, double factor,
                                           float energyScale) const;

  void findPeaks(double factor);

  int size_;
  int bins_;
  int step_;

  float scale_;     // 重ね合わせの補正倍率
  double expected_; // 1ステップの位相の進み(ビン1本分)

  RealFft fft_;
  std::vector<float> window_;
  std::vector<float> frame_;
  std::vector<std::complex<float>> spectrum_;
  std::vector<std::complex<float>> previousInput_;
  std::vector<std::complex<float>> output_;
  std::vector<std::complex<float>> previousOutput_;
  std::vector<float> power_;
  std::vector<int> owner_; // 担当のピーク(なければ-1)
  std::vector<float> accumulator_;
  std::vector<Peak> peaks_;
};
} // namespace Teller::Internal
