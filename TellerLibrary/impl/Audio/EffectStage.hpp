#pragma once

#include <array>

namespace Teller::Internal
{
  struct MixSettings;

  // 再生1つかチャンネル1つ分のエフェクト
  // LowPass、HighPass、左右の位置の順にかける
  // 値は前の周期の終わりの値から少しずつ変え、急な変化でプツッと鳴らないようにする
  // 全てのエフェクトが外れている間は音に触れない
  class EffectStage
  {
  public:
    explicit EffectStage(double sampleRate);

    // samplesは左右を交互に並べたframesフレームのステレオで、エフェクトをかけた音で上書きする
    // framesは1以上で渡す
    void process(float* samples, int frames, const MixSettings& settings);

  private:
    // LowPassかHighPassの1つ分の状態
    // 周波数を動かしても乱れにくい状態変数フィルター(SVF)で、特性は2次のButterworthフィルターと同じ
    struct Filter
    {
      // 前の周期の終わりの周波数で、0なら外れていた
      double appliedHertz = 0.0;

      // 下の係数を求めたときの周波数
      double designedHertz = 0.0;

      double a1 = 0.0;
      double a2 = 0.0;
      double a3 = 0.0;

      // 左右ごとに、次のサンプルへ持ち越す値
      std::array<double, 2> ic1{};
      std::array<double, 2> ic2{};
    };

    enum class FilterKind
    {
      lowPass,
      highPass,
    };

    // hertzが0なら外す
    void applyFilter(Filter& filter, FilterKind kind, float* samples, int frames, double hertz);

    void design(Filter& filter, double hertz) const;

    void applyPan(float* samples, int frames, double pan);

    double sampleRate_;

    Filter lowPass_;
    Filter highPass_;

    // 前の周期の終わりの左右の位置
    double appliedPan_ = 0.0;

    // 最初の周期は、前の周期の値がないので今の値から始める
    bool started_ = false;
  };
}
