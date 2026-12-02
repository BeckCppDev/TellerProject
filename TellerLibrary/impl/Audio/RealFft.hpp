#pragma once

#include <complex>
#include <vector>

namespace Teller::Internal
{
  // 実数のFFT
  // 偶数番目を実部、奇数番目を虚部にした長さsize/2の複素数のFFTで求める
  class RealFft
  {
  public:
    // sizeは4以上の2の累乗
    explicit RealFft(int size);

    // inのsize個を変換し、outにsize/2+1個を書く
    // 正規化しない
    void forward(const float* in, std::complex<float>* out);

    // forward()の逆変換で、outのsize個は元のsize倍になる
    void inverse(const std::complex<float>* in, float* out);

  private:
    // ビット反転の順に並べたwork_を、その場で変換する
    void transform(bool inverse);

    int size_;
    int half_;
    std::vector<std::complex<float>> work_;

    // ビット反転の順の位置
    std::vector<int> reversed_;

    // 長さhalf_の変換の回転因子
    std::vector<std::complex<float>> twiddles_;

    // 長さhalf_の結果を長さsize_の結果に組み直す回転因子
    std::vector<std::complex<float>> splits_;
  };
}
