#pragma once

#include <complex>
#include <vector>

namespace Teller::Internal {
// 実数のFFT(半分の長さの複素FFTを使用)
class RealFft {
public:
  // sizeは4以上の2の累乗
  explicit RealFft(int size);

  // 出力はsize/2+1個(正規化なし)
  void forward(const float *in, std::complex<float> *out);

  // 出力はsize倍
  void inverse(const std::complex<float> *in, float *out);

private:
  // 入力はビット反転順のwork_
  void transform(bool inverse);

  int size_;
  int half_;
  std::vector<std::complex<float>> work_;
  std::vector<int> reversed_;                 // ビット反転順
  std::vector<std::complex<float>> twiddles_; // half_用の回転因子
  std::vector<std::complex<float>> splits_;   // size_の合成用の回転因子
};
} // namespace Teller::Internal
