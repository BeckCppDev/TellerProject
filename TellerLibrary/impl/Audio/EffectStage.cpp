#include <Audio/EffectStage.hpp>

#include <Audio/AudioState.hpp>

#include <freeverb/freeverb.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <utility>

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

    // 16ビットの音で表せる最小の大きさ(約-90dB)で、Delayの繰り返しがこれより小さくなったら鳴り終わりにする
    constexpr double silenceLevel = 1.0 / 32768.0;

    // Reverbの響きがこれより小さくなったら鳴り終わりにする(-60dB)
    constexpr double reverbEndLevel = 0.001;

    // Reverbの音は8つのくし形フィルターの和なので、バッファーの値の8倍を音の大きさの見積もりにする
    constexpr double reverbPeakScale = 8.0;

    // 部屋の広さ0と100での、響きが60dB小さくなるまでの秒数で、間の広さは比例で割り当てる
    // 0はFreeverbの元の一番狭い部屋(戻す割合0.7)とほぼ同じ長さ
    constexpr double minDecaySeconds = 0.72;
    constexpr double maxDecaySeconds = 5.0;

    // Delayのバッファーの最初のフレーム数
    constexpr int initialDelayCapacity = 1024;

    // Reverbの部屋の広さを設定し直すフレーム数
    constexpr int reverbBlockFrames = 32;

    bool isSilent(const float* samples, int frames)
    {
      const std::size_t count = static_cast<std::size_t>(frames) * channels;
      for (std::size_t i = 0; i < count; ++i)
      {
        if (samples[i] != 0.0f)
        {
          return false;
        }
      }
      return true;
    }
  }

  EffectStage::EffectStage(double sampleRate)
    : sampleRate_(sampleRate)
  {
  }

  EffectStage::~EffectStage() = default;

  void EffectStage::process(float* samples, int frames, const MixSettings& settings)
  {
    // 鳴らし始めの周期から、その時点の値でかける
    if (!started_)
    {
      started_ = true;
      lowPass_.appliedHertz = settings.lowPass;
      highPass_.appliedHertz = settings.highPass;
      delay_.appliedTime = settings.delayTime;
      delay_.appliedFeedback = settings.delayFeedback;
      reverb_.appliedSize = settings.reverbSize;
      reverb_.appliedMix = settings.reverbMix;
      appliedPan_ = settings.pan;
    }

    applyFilter(lowPass_, FilterKind::lowPass, samples, frames, settings.lowPass);
    applyFilter(highPass_, FilterKind::highPass, samples, frames, settings.highPass);
    applyDelay(samples, frames, settings.delayTime, settings.delayFeedback);
    applyReverb(samples, frames, settings.reverbSize, settings.reverbMix);
    applyPan(samples, frames, settings.pan);
  }

  bool EffectStage::hasTail() const
  {
    const bool delayTail = delay_.active && !isDelayDrained();
    const bool reverbTail = reverb_.appliedMix > 0.0 && !reverb_.drained;
    return delayTail || reverbTail;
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

  // 前の繰り返しを足した音を、繰り返す音の大きさの割合にしてバッファーに書く
  // 1回目の繰り返しは元の音のfeedback%、2回目はさらにそのfeedback%になる
  void EffectStage::applyDelay(float* samples, int frames, double timeMilliseconds, double feedback)
  {
    const double startFrames = delay_.appliedTime * sampleRate_ / 1000.0;
    const double endFrames = timeMilliseconds * sampleRate_ / 1000.0;
    const double startFeedback = delay_.appliedFeedback;
    delay_.appliedTime = timeMilliseconds;
    delay_.appliedFeedback = feedback;

    const bool off = startFeedback <= 0.0 && feedback <= 0.0;
    const double longest = (std::max)(startFrames, endFrames);
    const bool drained = static_cast<double>(delay_.silentFrames) > longest + 1.0;
    if (!delay_.active)
    {
      if (off)
      {
        return;
      }
      delay_.active = true;
      delay_.silentFrames = 0;
    }
    else if (off && drained)
    {
      // 次に入れたときに前の音が残らないよう消す
      std::fill(delay_.buffer.begin(), delay_.buffer.end(), 0.0f);
      delay_.active = false;
      return;
    }
    else if (drained && isSilent(samples, frames))
    {
      // 入力もバッファーの音もなければ計算を省く
      return;
    }

    // 読む位置を前後で補うので、間隔より2フレーム長くする
    growDelay(static_cast<int>(std::ceil(longest)) + 2);
    const int capacity = delay_.capacity;
    std::vector<float>& buffer = delay_.buffer;

    for (int frame = 0; frame < frames; ++frame)
    {
      // 間隔と大きさは、前の周期の終わりの値から1フレームずつ変える
      const double progress = static_cast<double>(frame + 1) / frames;
      const double delayFrames = startFrames + (endFrames - startFrames) * progress;
      const double gain = (startFeedback + (feedback - startFeedback) * progress) / 100.0;

      // 小数のフレームの間隔は、前後のフレームを線形補間して読む
      double readAt = delay_.writeAt - delayFrames;
      if (readAt < 0.0)
      {
        readAt += capacity;
      }
      int before = static_cast<int>(readAt);
      const double fraction = readAt - before;
      if (before >= capacity)
      {
        before -= capacity;
      }
      const int after = before + 1 == capacity ? 0 : before + 1;

      bool silent = true;
      for (int channel = 0; channel < channels; ++channel)
      {
        const double older = buffer[static_cast<std::size_t>(before) * channels + channel];
        const double newer = buffer[static_cast<std::size_t>(after) * channels + channel];
        const double repeated = fraction == 0.0 ? older : older + (newer - older) * fraction;

        float& sample = samples[static_cast<std::size_t>(frame) * channels + channel];
        const double input = sample;
        float next = static_cast<float>(gain * (input + repeated));
        freeverb::undenormalise(next);
        buffer[static_cast<std::size_t>(delay_.writeAt) * channels + channel] = next;
        sample = static_cast<float>(input + repeated);
        silent = silent && std::fabs(next) < silenceLevel;
      }
      delay_.silentFrames = silent ? delay_.silentFrames + 1 : 0;
      delay_.writeAt = delay_.writeAt + 1 == capacity ? 0 : delay_.writeAt + 1;
    }
  }

  void EffectStage::growDelay(int frames)
  {
    if (frames <= delay_.capacity)
    {
      return;
    }
    int capacity = (std::max)(initialDelayCapacity, delay_.capacity);
    while (capacity < frames)
    {
      capacity *= 2;
    }

    // 古い順に並べ直し、一番新しい音を元の長さの最後に置く
    // 伸ばした所は無音で、元の長さより前の音として読まれる
    std::vector<float> grown(static_cast<std::size_t>(capacity) * channels, 0.0f);
    for (int offset = 0; offset < delay_.capacity; ++offset)
    {
      const int from = (delay_.writeAt + offset) % delay_.capacity;
      for (int channel = 0; channel < channels; ++channel)
      {
        grown[static_cast<std::size_t>(offset) * channels + channel] = delay_.buffer[static_cast<std::size_t>(from) * channels + channel];
      }
    }
    delay_.writeAt = delay_.capacity;
    delay_.capacity = capacity;
    delay_.buffer = std::move(grown);
  }

  bool EffectStage::isDelayDrained() const
  {
    const double frames = delay_.appliedTime * sampleRate_ / 1000.0;
    return static_cast<double>(delay_.silentFrames) > frames + 1.0;
  }

  // 元の音と響きの音を、響きの大きさの割合で混ぜる
  void EffectStage::applyReverb(float* samples, int frames, double size, double mix)
  {
    const double startSize = reverb_.appliedSize;
    const double startMix = reverb_.appliedMix;
    reverb_.appliedSize = size;
    reverb_.appliedMix = mix;

    if (startMix <= 0.0 && mix <= 0.0)
    {
      // 次に入れたときに前の響きが残らないよう消す
      if (reverb_.model != nullptr && !reverb_.drained)
      {
        clearReverb();
      }
      reverb_.drained = true;
      return;
    }
    if (reverb_.model == nullptr)
    {
      reverb_.model = std::make_unique<freeverb::RevModel>(sampleRate_);
    }

    // 入ってくる音がない周期だけ、鳴り終わりの判定をする
    const bool silentInput = isSilent(samples, frames);

    // 入力も響きもなければ計算を省く
    if (reverb_.drained && silentInput)
    {
      return;
    }

    // 絞っている途中に次の音が来たら、残りの響きを消してから新しく響かせる
    // 残りは-60dBより小さく、新しい音にまぎれる
    if (reverb_.ending && !silentInput)
    {
      clearReverb();
    }

    reverb_.wet.resize(static_cast<std::size_t>(frames) * channels);
    for (int done = 0; done < frames;)
    {
      const int count = (std::min)(reverbBlockFrames, frames - done);
      const double progress = static_cast<double>(done + count) / frames;
      const double blockSize = startSize + (size - startSize) * progress;
      if (blockSize != reverb_.designedSize)
      {
        reverb_.model->setDecayTime(minDecaySeconds + (maxDecaySeconds - minDecaySeconds) * blockSize / 100.0);
        reverb_.designedSize = blockSize;
      }
      const std::size_t at = static_cast<std::size_t>(done) * channels;
      reverb_.model->process(samples + at, reverb_.wet.data() + at, count);
      done += count;
    }

    if (reverb_.ending)
    {
      // 響きに掛ける倍率を1フレームごとにfadeFrames分の1ずつ下げ、0まで下げた後の響きは0にする
      for (int frame = 0; frame < frames; ++frame)
      {
        reverb_.endingFrames = (std::min)(reverb_.endingFrames + 1, fadeFrames);
        const double gain = 1.0 - static_cast<double>(reverb_.endingFrames) / fadeFrames;
        for (int channel = 0; channel < channels; ++channel)
        {
          float& sample = reverb_.wet[static_cast<std::size_t>(frame) * channels + channel];
          sample = static_cast<float>(sample * gain);
        }
      }
    }

    for (int frame = 0; frame < frames; ++frame)
    {
      // 響きの大きさは、前の周期の終わりの値から1フレームずつ変える
      const double wetRatio = (startMix + (mix - startMix) * (frame + 1) / frames) / 100.0;
      for (int channel = 0; channel < channels; ++channel)
      {
        const std::size_t at = static_cast<std::size_t>(frame) * channels + channel;
        const double dry = samples[at];
        const double wet = reverb_.wet[at];
        samples[at] = static_cast<float>(wetRatio == 1.0 ? wet : dry * (1.0 - wetRatio) + wet * wetRatio);
      }
    }

    if (reverb_.ending)
    {
      if (reverb_.endingFrames >= fadeFrames)
      {
        clearReverb();
      }
      return;
    }

    reverb_.drained = false;
    if (silentInput && reverb_.model->peak() * reverbPeakScale < reverbEndLevel)
    {
      // 絞る設定なら次の周期から絞り、絞らない設定ならここで切る
      if constexpr (fadeEnabled)
      {
        reverb_.ending = true;
      }
      else
      {
        clearReverb();
      }
    }
  }

  void EffectStage::clearReverb()
  {
    reverb_.model->mute();
    reverb_.drained = true;
    reverb_.ending = false;
    reverb_.endingFrames = 0;
  }

  // 寄せた側の音を左右の平均へ近づけ、反対側の音を小さくする
  // -100では左右の平均を左だけから鳴らす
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

      // 中央からどれだけ寄せたかで、0から1
      const double amount = std::fabs(position) / 100.0;

      const std::size_t at = static_cast<std::size_t>(frame) * channels;
      const double left = samples[at];
      const double right = samples[at + 1];
      const double average = (left + right) / 2.0;
      if (position < 0.0)
      {
        samples[at] = static_cast<float>(left + (average - left) * amount);
        samples[at + 1] = static_cast<float>(right * (1.0 - amount));
      }
      else
      {
        samples[at] = static_cast<float>(left * (1.0 - amount));
        samples[at + 1] = static_cast<float>(right + (average - right) * amount);
      }
    }
  }
}
