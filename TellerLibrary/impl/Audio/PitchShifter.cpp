#include <Audio/PitchShifter.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>

// J. Laroche, M. Dolson (1999)
// IEEE WASPAA / IEEE Transactions on Speech and Audio Processing
namespace Teller::Internal {
namespace {
// ピークに連動する片側のビン数
constexpr int lockedHalfWidth = 4;
} // namespace

PitchShifter::PitchShifter(int frameSize, int oversampling)
    : size_(frameSize), bins_(frameSize / 2 + 1),
      step_(frameSize / oversampling), fft_(frameSize),
      window_(static_cast<std::size_t>(frameSize)),
      frame_(static_cast<std::size_t>(frameSize)),
      spectrum_(static_cast<std::size_t>(bins_)),
      previousInput_(static_cast<std::size_t>(bins_)),
      output_(static_cast<std::size_t>(bins_)),
      previousOutput_(static_cast<std::size_t>(bins_)),
      power_(static_cast<std::size_t>(bins_)),
      owner_(static_cast<std::size_t>(bins_)),
      accumulator_(static_cast<std::size_t>(frameSize + step_), 0.0f) {
  for (int n = 0; n < size_; ++n) {
    window_[n] = static_cast<float>(
        0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * n / size_));
  }

  // 窓の重なりと逆変換の倍率の補正
  scale_ = static_cast<float>(1.0 / (oversampling * 0.375 * size_));
  expected_ = 2.0 * std::numbers::pi * step_ / size_;
}

void PitchShifter::reset() {
  std::fill(previousInput_.begin(), previousInput_.end(),
            std::complex<float>{});
  std::fill(previousOutput_.begin(), previousOutput_.end(),
            std::complex<float>{});
  std::fill(accumulator_.begin(), accumulator_.end(), 0.0f);
}

void PitchShifter::processFrame(double factor, const float *frame, float *out) {
  // 窓の中心を位相の基準に変更
  const int half = size_ / 2;
  for (int n = 0; n < size_; ++n) {
    frame_[(n + half) % size_] = frame[n] * window_[n];
  }
  fft_.forward(frame_.data(), spectrum_.data());
  for (int k = 0; k < bins_; ++k) {
    power_[k] = std::norm(spectrum_[k]);
  }
  findPeaks(factor);

  // エネルギーの維持
  const float energyScale = static_cast<float>(std::sqrt(1.0 / factor));

  // 移動先に最も近いピーク
  std::size_t nearest = 0;
  for (int j = 0; j < bins_; ++j) {
    while (nearest + 1 < peaks_.size() &&
           std::abs(peaks_[nearest + 1].target - j) <
               std::abs(peaks_[nearest].target - j)) {
      ++nearest;
    }
    if (!peaks_.empty() &&
        std::abs(peaks_[nearest].target - j) <= lockedHalfWidth) {
      const Peak &peak = peaks_[nearest];
      const int source = j - peak.offset;
      // 他のピークのビンを除外
      const bool readable = source >= 0 && source < bins_ &&
                            (owner_[source] < 0 || owner_[source] == peak.bin);
      output_[j] =
          readable ? spectrum_[source] * peak.rotation : std::complex<float>{};
    } else {
      output_[j] = scaled(j, factor, energyScale);
    }
  }
  previousInput_ = spectrum_;
  previousOutput_ = output_;

  output_[0] = {output_[0].real(), 0.0f};
  output_[bins_ - 1] = {output_[bins_ - 1].real(), 0.0f};
  fft_.inverse(output_.data(), frame_.data());

  for (int n = 0; n < size_; ++n) {
    accumulator_[n] += frame_[(n + half) % size_] * window_[n] * scale_;
  }
  std::copy(accumulator_.begin(), accumulator_.begin() + step_, out);
  std::copy(accumulator_.begin() + step_, accumulator_.end(),
            accumulator_.begin());
  std::fill(accumulator_.end() - step_, accumulator_.end(), 0.0f);
}

// 位相差による周波数の推定
double PitchShifter::frequencyOf(int bin) const {
  double advance = std::arg(spectrum_[bin] * std::conj(previousInput_[bin])) -
                   expected_ * bin;
  advance -=
      2.0 * std::numbers::pi * std::round(advance / (2.0 * std::numbers::pi));
  return bin + advance / expected_;
}

std::complex<float> PitchShifter::scaled(int bin, double factor,
                                         float energyScale) const {
  const double position = bin / factor;
  if (position > bins_ - 1) {
    return {};
  }

  const int source = static_cast<int>(std::lround(position));
  if (owner_[source] >= 0) { // ピークに連動するビン
    return {};
  }
  const float magnitude = std::sqrt(power_[source]) * energyScale;
  if (magnitude <= 0.0f) {
    return {};
  }

  // 前の出力がなければ入力の位相
  const double frequency = frequencyOf(source) * factor;
  const double previous = std::norm(previousOutput_[bin]) > 0.0f
                              ? std::arg(previousOutput_[bin])
                              : std::arg(spectrum_[source]);
  return std::polar(magnitude,
                    static_cast<float>(previous + expected_ * frequency));
}

// ピークの検出と移動先・位相の決定
void PitchShifter::findPeaks(double factor) {
  peaks_.clear();
  std::fill(owner_.begin(), owner_.end(), -1);
  for (int k = 2; k < bins_ - 2; ++k) {
    const float p = power_[k];
    if (!(p > power_[k - 1] && p > power_[k - 2] && p >= power_[k + 1] &&
          p >= power_[k + 2])) {
      continue;
    }

    // 最も近いピークに割り当て
    for (int i = (std::max)(0, k - lockedHalfWidth);
         i <= (std::min)(bins_ - 1, k + lockedHalfWidth); ++i) {
      if (owner_[i] < 0 || std::abs(i - k) < std::abs(i - owner_[i])) {
        owner_[i] = k;
      }
    }

    // 移動はビン単位(端数は位相で補正)
    const double frequency = frequencyOf(k);
    const double target = frequency * factor;
    const int offset = static_cast<int>(std::lround(target - frequency));
    const int moved = k + offset;
    if (moved < 0 || moved >= bins_) {
      continue;
    }

    const double previous = std::norm(previousOutput_[moved]) > 0.0f
                                ? std::arg(previousOutput_[moved])
                                : std::arg(spectrum_[k]);
    const double phase = previous + expected_ * target;
    const float magnitude = std::sqrt(p);
    if (magnitude <= 0.0f) {
      continue;
    }

    const std::complex<float> rotation =
        std::polar(1.0f, static_cast<float>(phase)) * std::conj(spectrum_[k]) /
        magnitude;
    peaks_.push_back({moved, offset, rotation, k});
  }

  std::stable_sort(
      peaks_.begin(), peaks_.end(),
      [](const Peak &a, const Peak &b) { return a.target < b.target; });
}
} // namespace Teller::Internal
