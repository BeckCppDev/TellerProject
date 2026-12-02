#include <Audio/PitchStage.hpp>

#include <Audio/AudioState.hpp>
#include <Audio/PitchShifter.hpp>

#include <algorithm>
#include <cstddef>

namespace Teller::Internal
{
  namespace
  {
    constexpr int frameSize = PitchStage::delayFrames;

    // フレームを重ねる数
    // 多いほど音が崩れにくく、計算が重くなる
    constexpr int oversampling = 4;

    constexpr int stepSize = frameSize / oversampling;

    // 計算を始めるときに、今のフレームの前のフレームも処理し直せる長さ
    constexpr int historyFrames = frameSize + stepSize * (oversampling - 1);

    // フレームを1つ処理した後に、次の音を書く位置
    constexpr int frameStartAt = historyFrames - stepSize;

    // フレームに使うcompensationの位置
    // 速度を変えている間に高さがずれないよう、フレームの中心から、周波数を位相の差で求める分の半ステップ前の音に合わせる
    constexpr int compensationAt = historyFrames - frameSize / 2 - stepSize / 2;

    constexpr int channels = 2;

    // 高さを変えた音への切り替えにかける長さは1フレーム分
    constexpr double mixStep = 1.0 / frameSize;

    // 高さの倍率の範囲
    constexpr double minFactor = minRatePercent / 100.0;
    constexpr double maxFactor = maxRatePercent / 100.0;
  }

  PitchStage::PitchStage()
    : compensations_(historyFrames, 1.0)
    , writeAt_(frameStartAt)
  {
    for (int channel = 0; channel < channels; ++channel)
    {
      history_[channel].assign(historyFrames, 0.0f);
      shifted_[channel].assign(stepSize, 0.0f);
    }
  }

  PitchStage::~PitchStage() = default;

  void PitchStage::process(const float* in, float* out, int frames, double pitch, double compensation)
  {
    for (int frame = 0; frame < frames; ++frame)
    {
      compensations_[writeAt_] = compensation;
      for (int channel = 0; channel < channels; ++channel)
      {
        const std::size_t at = static_cast<std::size_t>(frame) * channels + channel;
        history_[channel][writeAt_] = in[at];

        // 高さを変えた音と同じだけ遅らせた音
        const float dry = history_[channel][writeAt_ - delayFrames];
        if (mix_ == 0.0)
        {
          out[at] = dry;
        }
        else
        {
          const float wet = shifted_[channel][writeAt_ - frameStartAt];
          out[at] = static_cast<float>(dry + (wet - dry) * mix_);
        }
      }

      if (mix_ < mixTarget_)
      {
        mix_ = (std::min)(mixTarget_, mix_ + mixStep);
      }
      else if (mix_ > mixTarget_)
      {
        mix_ = (std::max)(mixTarget_, mix_ - mixStep);
      }

      ++writeAt_;
      if (writeAt_ == historyFrames)
      {
        endFrame(std::clamp(pitch * compensations_[compensationAt], minFactor, maxFactor));
      }
    }
  }

  void PitchStage::reset()
  {
    for (int channel = 0; channel < channels; ++channel)
    {
      std::fill(history_[channel].begin(), history_[channel].end(), 0.0f);
      std::fill(shifted_[channel].begin(), shifted_[channel].end(), 0.0f);
    }
    std::fill(compensations_.begin(), compensations_.end(), 1.0);
    writeAt_ = frameStartAt;

    // 次に高さを変え始めるときに、PitchShifterの状態も消す
    running_ = false;
    mix_ = 0.0;
    mixTarget_ = 0.0;
  }

  void PitchStage::endFrame(double factor)
  {
    const bool shifting = factor != 1.0;
    if (!shifting && mix_ == 0.0)
    {
      running_ = false;
    }
    else
    {
      if (!running_)
      {
        // 前のフレームを倍率1で処理し直し、ずっと計算していたときと同じ状態から始める
        // 倍率1の計算は元の音とほぼ同じになるので、遅らせただけの音から途切れずに切り替わる
        running_ = true;
        if (mid_ == nullptr)
        {
          mid_ = std::make_unique<PitchShifter>(frameSize, oversampling);
          side_ = std::make_unique<PitchShifter>(frameSize, oversampling);
          midFrame_.resize(frameSize);
          sideFrame_.resize(frameSize);
          midShifted_.resize(stepSize);
          sideShifted_.resize(stepSize);
        }
        mid_->reset();
        side_->reset();
        for (int back = oversampling - 1; back > 0; --back)
        {
          shiftFrame(1.0, historyFrames - frameSize - back * stepSize);
        }
      }

      // 倍率が1に戻った後も、遅らせただけの音へ切り替え終わるまでは計算を続ける
      shiftFrame(factor, historyFrames - frameSize);
      mixTarget_ = shifting ? 1.0 : 0.0;
    }

    for (std::vector<float>& history : history_)
    {
      std::copy(history.begin() + stepSize, history.end(), history.begin());
    }
    std::copy(compensations_.begin() + stepSize, compensations_.end(), compensations_.begin());
    writeAt_ = frameStartAt;
  }

  void PitchStage::shiftFrame(double factor, int at)
  {
    for (int n = 0; n < frameSize; ++n)
    {
      const float left = history_[0][at + n];
      const float right = history_[1][at + n];
      midFrame_[n] = (left + right) * 0.5f;
      sideFrame_[n] = (left - right) * 0.5f;
    }
    mid_->processFrame(factor, midFrame_.data(), midShifted_.data());
    side_->processFrame(factor, sideFrame_.data(), sideShifted_.data());

    for (int n = 0; n < stepSize; ++n)
    {
      shifted_[0][n] = midShifted_[n] + sideShifted_[n];
      shifted_[1][n] = midShifted_[n] - sideShifted_[n];
    }
  }
}
