#include <Audio/EffectStage.hpp>

#include <Audio/AudioState.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace Teller::Internal
{
  namespace
  {
    constexpr int channels = 2;

    // フィルターの係数を求め直すフレーム数
    // 周波数を変えている間に段にならないよう短くする
    constexpr int filterBlockFrames = 32;

    // Qの逆数で、この値ならButterworthフィルターになる
    constexpr double damping = std::numbers::sqrt2;

    // 持ち越す値がここまで小さくなったら0にし、計算の遅い非正規化数にしない
    constexpr double flushBelow = 1e-25;

    void flush(double& value)
    {
      if (std::fabs(value) < flushBelow)
      {
        value = 0.0;
      }
    }
  }

  EffectStage::EffectStage(double sampleRate)
    : sampleRate_(sampleRate)
  {
  }

  void EffectStage::process(float* samples, int frames, const MixSettings& settings)
  {
    // 鳴らし始めの周期から、その時点の値でかける
    if (!started_)
    {
      started_ = true;
      lowPass_.appliedHertz = settings.lowPass;
      highPass_.appliedHertz = settings.highPass;
      appliedPan_ = settings.pan;
    }

    applyFilter(lowPass_, FilterKind::lowPass, samples, frames, settings.lowPass);
    applyFilter(highPass_, FilterKind::highPass, samples, frames, settings.highPass);
    applyPan(samples, frames, settings.pan);
  }

  void EffectStage::applyFilter(Filter& filter, FilterKind kind, float* samples, int frames, double hertz)
  {
    const double startHertz = filter.appliedHertz;
    filter.appliedHertz = hertz;

    // 外れたままの間は音に触れず、次に入れたときに前の音が残らないよう持ち越す値を消す
    if (startHertz <= 0.0 && hertz <= 0.0)
    {
      filter.ic1 = {};
      filter.ic2 = {};
      return;
    }

    // 入れる周期と外す周期は周波数を動かさず、元の音とフィルターを通した音を入れ替えるだけにする
    // 周波数を大きく動かしながら入れ替えると段ができる
    const double fromHertz = startHertz > 0.0 ? startHertz : hertz;
    const double toHertz = hertz > 0.0 ? hertz : startHertz;

    // 周期の中では周波数を等比で動かし、低い周波数で変わる割合が大きくなりすぎないようにする
    // 音はゲームの進行に影響しないので、環境で結果が変わりうるstd::logとstd::expを使ってよい
    const double fromLog = std::log(fromHertz);
    const double toLog = std::log(toHertz);

    // フィルターを通した音の割合で、1なら通した音だけを出す
    const double fromWet = startHertz > 0.0 ? 1.0 : 0.0;
    const double toWet = hertz > 0.0 ? 1.0 : 0.0;

    for (int done = 0; done < frames;)
    {
      const int count = (std::min)(filterBlockFrames, frames - done);
      const double progress = static_cast<double>(done + count) / frames;
      const double blockHertz = fromHertz == toHertz ? toHertz : std::exp(fromLog + (toLog - fromLog) * progress);
      if (blockHertz != filter.designedHertz)
      {
        design(filter, blockHertz);
      }

      for (int frame = done; frame < done + count; ++frame)
      {
        const double wet = fromWet + (toWet - fromWet) * (frame + 1) / frames;
        for (int channel = 0; channel < channels; ++channel)
        {
          float& sample = samples[static_cast<std::size_t>(frame) * channels + channel];
          const double input = sample;

          // v2がLowPass、v1がBandPassの出力で、HighPassの出力はそれらを元の音から引いて求める
          const double v3 = input - filter.ic2[channel];
          const double v1 = filter.a1 * filter.ic1[channel] + filter.a2 * v3;
          const double v2 = filter.ic2[channel] + filter.a2 * filter.ic1[channel] + filter.a3 * v3;
          filter.ic1[channel] = 2.0 * v1 - filter.ic1[channel];
          filter.ic2[channel] = 2.0 * v2 - filter.ic2[channel];
          const double output = kind == FilterKind::lowPass ? v2 : input - damping * v1 - v2;

          sample = static_cast<float>(wet == 1.0 ? output : input + (output - input) * wet);
        }
      }
      done += count;
    }

    for (int channel = 0; channel < channels; ++channel)
    {
      flush(filter.ic1[channel]);
      flush(filter.ic2[channel]);
    }
  }

  // Andrew Simper(Cytomic)の技術文書SvfLinearTrapOptimised2の、台形則で離散化したSVFの節点方程式を解いた式で係数を求める
  // gは双一次変換で削り始める周波数を合わせる値
  // LowPassとHighPassで係数は同じで、出力の取り出し方だけが違う
  void EffectStage::design(Filter& filter, double hertz) const
  {
    filter.designedHertz = hertz;
    const double g = std::tan(std::numbers::pi * hertz / sampleRate_);
    filter.a1 = 1.0 / (1.0 + g * (g + damping));
    filter.a2 = g * filter.a1;
    filter.a3 = g * filter.a2;
  }

  // 反対側の音を小さくするだけで、左右を混ぜ直さない
  void EffectStage::applyPan(float* samples, int frames, double pan)
  {
    const double startPan = appliedPan_;
    appliedPan_ = pan;
    if (startPan == 0.0 && pan == 0.0)
    {
      return;
    }

    for (int frame = 0; frame < frames; ++frame)
    {
      // 前の周期の終わりの位置から1フレームずつ変える
      const double position = startPan + (pan - startPan) * (frame + 1) / frames;
      const double leftGain = position > 0.0 ? 1.0 - position / 100.0 : 1.0;
      const double rightGain = position < 0.0 ? 1.0 + position / 100.0 : 1.0;
      const std::size_t at = static_cast<std::size_t>(frame) * channels;
      samples[at] = static_cast<float>(samples[at] * leftGain);
      samples[at + 1] = static_cast<float>(samples[at + 1] * rightGain);
    }
  }
}
