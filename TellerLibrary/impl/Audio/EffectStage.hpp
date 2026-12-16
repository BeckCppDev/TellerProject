#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace freeverb {
class RevModel;
}

namespace Teller::Internal {
struct MixSettings;

// LowPass -> HighPass -> Delay -> Reverb -> Pan
class EffectStage {
public:
  explicit EffectStage(double sampleRate);
  ~EffectStage();

  EffectStage(const EffectStage &) = delete;
  EffectStage &operator=(const EffectStage &) = delete;

  // 左右交互のステレオ(上書き)
  void process(float *samples, int frames, const MixSettings &settings);

  // trueの間は入力がなくてもprocess()が必要
  [[nodiscard]] bool hasTail() const;

private:
  // 状態変数フィルター(2次のButterworth)
  struct Filter {
    double appliedHertz = 0.0;  // 前の周期の値(無効なら0)
    double designedHertz = 0.0; // 適用済みの周波数

    double a1 = 0.0;
    double a2 = 0.0;
    double a3 = 0.0;

    // 左右ごとの内部状態
    std::array<double, 2> ic1{};
    std::array<double, 2> ic2{};
  };

  enum class FilterKind {
    lowPass,
    highPass,
  };

  struct Delay {
    // 前の周期の値
    double appliedTime = 0.0;     // 秒
    double appliedFeedback = 0.0; // %

    std::vector<float> buffer; // 左右交互のリングバッファー
    int capacity = 0;          // フレーム数
    int writeAt = 0;

    std::int64_t silentFrames = 0; // 無音の継続フレーム数
    bool active = false;
  };

  struct Reverb {
    // 前の周期の値(%)
    double appliedSize = 0.0;
    double appliedMix = 0.0;

    std::unique_ptr<freeverb::RevModel> model; // 初回使用時に作成
    double designedSize = -1.0;                // 適用済みの広さ

    bool drained = true; // 残響なし
    bool ending = false; // 残響のフェードアウト中
    int endingFrames = 0;

    std::vector<float> wet; // 残響のみ
  };

  void applyFilter(Filter &filter, FilterKind kind, float *samples, int frames,
                   double hertz);

  void design(Filter &filter, double hertz) const;

  void applyDelay(float *samples, int frames, double timeSeconds,
                  double feedback);
  void growDelay(int frames);
  [[nodiscard]] bool isDelayDrained() const;

  void applyReverb(float *samples, int frames, double size, double mix);
  void clearReverb();

  void applyPan(float *samples, int frames, double pan);

  double sampleRate_;

  Filter lowPass_;
  Filter highPass_;
  Delay delay_;
  Reverb reverb_;

  double appliedPan_ = 0.0; // 前の周期の値
  bool started_ = false;    // 初回の補間防止
};
} // namespace Teller::Internal
