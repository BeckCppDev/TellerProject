#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace freeverb
{
  class RevModel;
}

namespace Teller::Internal
{
  struct MixSettings;

  // 再生1つかチャンネル1つ分のエフェクト
  // LowPass、HighPass、Delay、Reverb、左右の位置の順にかける
  // 値は前の周期の終わりの値から少しずつ変え、急な変化でプツッと鳴らないようにする
  // 全てのエフェクトが外れている間は音に触れない
  class EffectStage
  {
  public:
    explicit EffectStage(double sampleRate);
    ~EffectStage();

    EffectStage(const EffectStage&) = delete;
    EffectStage& operator=(const EffectStage&) = delete;

    // samplesは左右を交互に並べたframesフレームのステレオで、エフェクトをかけた音で上書きする
    // framesは1以上で渡す
    void process(float* samples, int frames, const MixSettings& settings);

    // DelayかReverbの響きが、まだ聞こえる大きさで残っていればtrue
    // Reverbは、鳴り終わりに響きを絞っている間もtrue
    // 入れる音がなくなっても、これがtrueの間はprocess()を呼び続ける
    [[nodiscard]] bool hasTail() const;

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

    struct Delay
    {
      // 前の周期の終わりの間隔(ms)と、繰り返す音の大きさ(%)
      double appliedTime = 0.0;
      double appliedFeedback = 0.0;

      // 次に繰り返す音を書く、左右を交互に並べたリングバッファー
      // 長さは間隔に足りるよう、必要になったときに伸ばす
      std::vector<float> buffer;
      int capacity = 0;
      int writeAt = 0;

      // 聞こえない大きさの音を続けて書いたフレーム数
      // 間隔より長くなれば、バッファーから聞こえる音はもう出ない
      std::int64_t silentFrames = 0;

      // バッファーを使っているか
      bool active = false;
    };

    struct Reverb
    {
      // 前の周期の終わりの部屋の広さと響きの大きさ(%)
      double appliedSize = 0.0;
      double appliedMix = 0.0;

      // 最初に響きの大きさを0より大きくしたときに作る
      std::unique_ptr<freeverb::RevModel> model;

      // modelに設定した部屋の広さ
      double designedSize = -1.0;

      // 響きが消えたか
      // trueのときは、modelのバッファーも空にしてある
      bool drained = true;

      // 鳴り終わりに向けて響きを絞っている途中ならtrue
      bool ending = false;

      // 絞り始めてから進めたフレーム数
      int endingFrames = 0;

      // 響きだけの音
      std::vector<float> wet;
    };

    // hertzが0なら外す
    void applyFilter(Filter& filter, FilterKind kind, float* samples, int frames, double hertz);

    void design(Filter& filter, double hertz) const;

    // feedbackが0で、前の繰り返しが出切ったら外す
    void applyDelay(float* samples, int frames, double timeMilliseconds, double feedback);

    // バッファーの長さをframes以上にし、書いてある音の並びは保つ
    void growDelay(int frames);

    // バッファーから聞こえる音がもう出ないならtrue
    [[nodiscard]] bool isDelayDrained() const;

    // mixが0なら外す
    // 入れる音が無音で、響きが-60dBより小さくなったら、約10msかけて絞ってから鳴り終わりにする
    void applyReverb(float* samples, int frames, double size, double mix);

    // 残っている響きを消し、鳴り終わった状態にする
    void clearReverb();

    void applyPan(float* samples, int frames, double pan);

    double sampleRate_;

    Filter lowPass_;
    Filter highPass_;
    Delay delay_;
    Reverb reverb_;

    // 前の周期の終わりの左右の位置
    double appliedPan_ = 0.0;

    // 最初の周期は、前の周期の値がないので今の値から始める
    bool started_ = false;
  };
}
