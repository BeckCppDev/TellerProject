#pragma once

#include <Audio/RealFft.hpp>

#include <complex>
#include <vector>

namespace Teller::Internal
{
  // 1チャンネル分の高さの変更(位相ボコーダー)
  // 次の2つの論文の方法を元にする
  //   J. Laroche and M. Dolson, "New phase-vocoder techniques for pitch-shifting, harmonizing and other exotic effects", IEEE WASPAA 1999
  //   J. Laroche and M. Dolson, "Improved phase vocoder time-scale modification of audio", IEEE Transactions on Speech and Audio Processing, 1999
  // 出力のビンごとに、ずらした先のピークの近くはピークの周りをまとめてずらして位相をロックし、それ以外は周波数を倍率に比例させて読む
  // 出力のビンは入力の1か所だけから読む
  class PitchShifter
  {
  public:
    // frameSizeは2の累乗で、oversamplingで割り切れること
    PitchShifter(int frameSize, int oversampling);

    void reset();

    // frameからframeSize個を読み、出来上がったframeSize/oversampling個をoutへ書く
    // 次の呼び出しには、frameSize/oversamplingだけ後ろから始まるフレームを渡す
    // 出力は、フレームの最後の音からframeSizeだけ遅れる
    // factorは高さの倍率
    void processFrame(double factor, const float* frame, float* out);

  private:
    // まとめてずらすピーク1つ
    struct Peak
    {
      // ずらした先のビン
      int target;

      // ずらすビンの数
      int offset;

      // 周りのビンに掛けて位相を回す値
      std::complex<float> rotation;

      // 入力のピークのビン
      int bin;
    };

    // ビンbinの本当の周波数(ビン単位)
    [[nodiscard]] double frequencyOf(int bin) const;

    // 出力のビンbinを、周波数を倍率に比例させて読んで作る
    [[nodiscard]] std::complex<float> scaled(int bin, double factor, float energyScale) const;

    void findPeaks(double factor);

    int size_;
    int bins_;
    int step_;

    // 重ね合わせた後の大きさを戻す倍率
    float scale_;

    // 周波数がビン1本分の音が、1ステップで進む位相
    double expected_;

    RealFft fft_;
    std::vector<float> window_;
    std::vector<float> frame_;
    std::vector<std::complex<float>> spectrum_;
    std::vector<std::complex<float>> previousInput_;
    std::vector<std::complex<float>> output_;
    std::vector<std::complex<float>> previousOutput_;
    std::vector<float> power_;

    // 入力のビンを持つピークのビンで、持ち主がなければ-1
    std::vector<int> owner_;

    std::vector<float> accumulator_;

    std::vector<Peak> peaks_;
  };
}
