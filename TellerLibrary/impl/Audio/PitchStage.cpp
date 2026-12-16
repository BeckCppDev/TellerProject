#include <Audio/PitchStage.hpp>

#include <Audio/AudioState.hpp>
#include <Audio/PitchShifter.hpp>

#include <algorithm>
#include <cstddef>

namespace Teller::Internal {
namespace {
constexpr int frameSize = PitchStage::delayFrames;
constexpr int oversampling = 4; // 品質と負荷の調整値
constexpr int stepSize = frameSize / oversampling;

// 再開時の再処理分を含む
constexpr int historyFrames = frameSize + stepSize * (oversampling - 1);

// フレーム処理後の書き込み位置
constexpr int frameStartAt = historyFrames - stepSize;

// 位相差の測定区間の中央
constexpr int compensationAt = historyFrames - frameSize / 2 - stepSize / 2;

constexpr int channels = 2;

constexpr double mixStep = 1.0 / frameSize; // 1フレーム分のクロスフェード

constexpr double minFactor = minRatePercent / 100.0;
constexpr double maxFactor = maxRatePercent / 100.0;
} // namespace

PitchStage::PitchStage()
    : compensations_(historyFrames, 1.0), writeAt_(frameStartAt) {
  for (int channel = 0; channel < channels; ++channel) {
    history_[channel].assign(historyFrames, 0.0f);
    shifted_[channel].assign(stepSize, 0.0f);
  }
}

PitchStage::~PitchStage() = default;

void PitchStage::process(const float *in, float *out, int frames, double pitch,
                         double compensation) {
  for (int frame = 0; frame < frames; ++frame) {
    compensations_[writeAt_] = compensation;
    for (int channel = 0; channel < channels; ++channel) {
      const std::size_t at =
          static_cast<std::size_t>(frame) * channels + channel;
      history_[channel][writeAt_] = in[at];

      // 遅延を揃えた元の音
      const float dry = history_[channel][writeAt_ - delayFrames];
      if (mix_ == 0.0) {
        out[at] = dry;
      } else {
        const float wet = shifted_[channel][writeAt_ - frameStartAt];
        out[at] = static_cast<float>(dry + (wet - dry) * mix_);
      }
    }

    if (mix_ < mixTarget_) {
      mix_ = (std::min)(mixTarget_, mix_ + mixStep);
    } else if (mix_ > mixTarget_) {
      mix_ = (std::max)(mixTarget_, mix_ - mixStep);
    }

    ++writeAt_;
    if (writeAt_ == historyFrames) {
      endFrame(std::clamp(pitch * compensations_[compensationAt], minFactor,
                          maxFactor));
    }
  }
}

void PitchStage::reset() {
  for (int channel = 0; channel < channels; ++channel) {
    std::fill(history_[channel].begin(), history_[channel].end(), 0.0f);
    std::fill(shifted_[channel].begin(), shifted_[channel].end(), 0.0f);
  }
  std::fill(compensations_.begin(), compensations_.end(), 1.0);
  writeAt_ = frameStartAt;

  // PitchShifterの初期化は再開時
  running_ = false;
  mix_ = 0.0;
  mixTarget_ = 0.0;
}

void PitchStage::endFrame(double factor) {
  const bool shifting = factor != 1.0;
  if (!shifting && mix_ == 0.0) { // 計算の省略
    running_ = false;
  } else {
    if (!running_) {
      // 再開時の途切れ防止
      running_ = true;
      if (mid_ == nullptr) {
        mid_ = std::make_unique<PitchShifter>(frameSize, oversampling);
        side_ = std::make_unique<PitchShifter>(frameSize, oversampling);
        midFrame_.resize(frameSize);
        sideFrame_.resize(frameSize);
        midShifted_.resize(stepSize);
        sideShifted_.resize(stepSize);
      }
      mid_->reset();
      side_->reset();
      for (int back = oversampling - 1; back > 0; --back) {
        shiftFrame(1.0, historyFrames - frameSize - back * stepSize);
      }
    }

    // クロスフェードの完了まで継続
    shiftFrame(factor, historyFrames - frameSize);
    mixTarget_ = shifting ? 1.0 : 0.0;
  }

  for (std::vector<float> &history : history_) {
    std::copy(history.begin() + stepSize, history.end(), history.begin());
  }
  std::copy(compensations_.begin() + stepSize, compensations_.end(),
            compensations_.begin());
  writeAt_ = frameStartAt;
}

void PitchStage::shiftFrame(double factor, int at) {
  for (int n = 0; n < frameSize; ++n) {
    const float left = history_[0][at + n];
    const float right = history_[1][at + n];
    midFrame_[n] = (left + right) * 0.5f;
    sideFrame_[n] = (left - right) * 0.5f;
  }
  mid_->processFrame(factor, midFrame_.data(), midShifted_.data());
  side_->processFrame(factor, sideFrame_.data(), sideShifted_.data());

  for (int n = 0; n < stepSize; ++n) {
    shifted_[0][n] = midShifted_[n] + sideShifted_[n];
    shifted_[1][n] = midShifted_[n] - sideShifted_[n];
  }
}
} // namespace Teller::Internal
