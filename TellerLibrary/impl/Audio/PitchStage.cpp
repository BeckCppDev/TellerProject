#include <Audio/PitchStage.hpp>

#include <smbPitchShift/smbPitchShift.hpp>

#include <algorithm>
#include <cstddef>

namespace Teller::Internal
{
  namespace
  {
    constexpr int fftFrameSize = PitchStage::delayFrames;

    // フレームを重ねる数
    // 多いほど音が崩れにくく、計算が重くなる
    constexpr int oversampling = 4;

    constexpr int stepSize = fftFrameSize / oversampling;

    // 計算を始めるときに、今のフレームの前のフレームも処理し直せる長さ
    constexpr int historyFrames = fftFrameSize + stepSize * (oversampling - 1);

    // フレームを1つ処理した後に、次の音を書く位置
    constexpr int frameStartAt = historyFrames - stepSize;

    constexpr int channels = 2;

    // 高さを変えた音への切り替えにかける長さは1フレーム分
    constexpr double mixStep = 1.0 / fftFrameSize;
  }

  PitchStage::PitchStage(double sampleRate)
    : sampleRate_(sampleRate)
    , writeAt_(frameStartAt)
  {
    for (int channel = 0; channel < channels; ++channel)
    {
      history_[channel].assign(historyFrames, 0.0f);
      shifted_[channel].assign(stepSize, 0.0f);
    }
  }

  PitchStage::~PitchStage() = default;

  void PitchStage::process(const float* in, float* out, int frames, double factor)
  {
    for (int frame = 0; frame < frames; ++frame)
    {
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
        endFrame(factor);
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
    writeAt_ = frameStartAt;

    // 次に高さを変え始めるときに、smb::PitchShifterの状態も消す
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
        for (int channel = 0; channel < channels; ++channel)
        {
          if (shifters_[channel] == nullptr)
          {
            shifters_[channel] = std::make_unique<smb::PitchShifter>(fftFrameSize, oversampling, sampleRate_);
          }
          shifters_[channel]->reset();
          for (int back = oversampling - 1; back > 0; --back)
          {
            shifters_[channel]->processFrame(1.0, history_[channel].data() + historyFrames - fftFrameSize - back * stepSize, shifted_[channel].data());
          }
        }
      }

      // 倍率が1に戻った後も、遅らせただけの音へ切り替え終わるまでは計算を続ける
      for (int channel = 0; channel < channels; ++channel)
      {
        shifters_[channel]->processFrame(factor, history_[channel].data() + historyFrames - fftFrameSize, shifted_[channel].data());
      }
      mixTarget_ = shifting ? 1.0 : 0.0;
    }

    for (std::vector<float>& history : history_)
    {
      std::copy(history.begin() + stepSize, history.end(), history.begin());
    }
    writeAt_ = frameStartAt;
  }
}
