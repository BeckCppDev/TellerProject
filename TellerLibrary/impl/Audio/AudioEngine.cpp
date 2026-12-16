#include <Audio/AudioBus.hpp>
#include <Audio/AudioState.hpp>

#include <Asset/AssetFiles.hpp>
#include <Loop/ClockInternal.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>

// 再生: デコード -> 48000Hzと速度の変換 -> 高さ -> エフェクト
// チャンネル: 合計 -> エフェクト -> 全体の合計 -> 出力
namespace Teller::Internal {
namespace {
constexpr int outputFrequency = 48000;
constexpr int outputChannels = 2;
constexpr SDL_AudioSpec outputSpec{SDL_AUDIO_F32, outputChannels,
                                   outputFrequency};

constexpr int frameBytes = static_cast<int>(sizeof(float)) * outputChannels;

constexpr int decodeChunkFrames = 1024; // 生成結果には影響なし

constexpr int controlFrames = 256; // 倍率の更新間隔

// 出力キューの目標量(送信直後)
constexpr int targetQueuedCycles = 2;
constexpr int minTargetQueuedFrames = outputFrequency / 20; // 50ms

constexpr int maxQueuedTargets = 4; // 目標量の倍数 超過分は破棄

// 周波数比の変更中は使い切っても数サンプル残留
constexpr int emptyQueuedFrames = outputFrequency / 1000; // 1ms

// 出力機器とのクロック差の補正
constexpr double rateAdjustGain = 0.01;
constexpr double maxRateAdjust = 0.005;

// stop()後のフェードアウト用
struct StoppingPlayback {
  std::unique_ptr<PlaybackState> playback;
  std::weak_ptr<ChannelState> channel;
};

struct Engine {
  bool libraryInitialized = false;

  SDL_AudioStream *device = nullptr;
  bool audioSubsystemInitialized = false;

  std::vector<float> mixed; // 全チャンネルの合計
  std::vector<float> scratch;
  std::vector<float> converted; // PitchStageの入力
  std::vector<float> discarded; // prime()の破棄用

  int frameRemainder = 0;           // 48000÷fpsの余り
  double averageQueuedBytes = -1.0; // 移動平均(未計測なら負)

  std::vector<StoppingPlayback> stopping;
};

// 破棄順対策
Engine &engine() {
  static auto *instance = new Engine;
  return *instance;
}

std::vector<AudioState *> &audios() {
  static auto *instance = new std::vector<AudioState *>;
  return *instance;
}

std::vector<ChannelState *> &channels() {
  static auto *instance = new std::vector<ChannelState *>;
  return *instance;
}

void logError(const char *what) {
  SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Teller::Audio: %s failed: %s",
               what, SDL_GetError());
}

bool initMixerLibrary() {
  Engine &state = engine();
  if (!state.libraryInitialized) {
    if (!MIX_Init()) {
      logError("MIX_Init");
      return false;
    }
    state.libraryInitialized = true;
  }
  return true;
}

// outBackによる範囲外の防止
Transition::Handlers limitedHandlers(double &value, double min, double max) {
  return {
      .read = [&value] { return value; },
      .apply = [&value, min,
                max](double applied) { value = std::clamp(applied, min, max); },
      .canSmooth = [] { return true; },
  };
}

// startは無効時の始点(0は無効)
Transition::Handlers filterHandlers(double &hertz, double start) {
  Transition::Handlers handlers =
      limitedHandlers(hertz, minFilterHertz, maxFilterHertz);
  handlers.read = [&hertz, start] { return hertz > 0.0 ? hertz : start; };
  handlers.apply = [&hertz, limit = handlers.apply](double applied) {
    if (applied == 0.0) {
      hertz = 0.0;
    } else {
      limit(applied);
    }
  };
  return handlers;
}

SDL_AudioStream *createStream(const SDL_AudioSpec &input,
                              const SDL_AudioSpec &output) {
  SDL_AudioStream *stream = SDL_CreateAudioStream(&input, &output);
  if (stream != nullptr) {
    // SDLによる自動破棄の防止
    SDL_SetBooleanProperty(SDL_GetAudioStreamProperties(stream),
                           SDL_PROP_AUDIOSTREAM_AUTO_CLEANUP_BOOLEAN, false);
  }
  return stream;
}

bool playTrack(MIX_Track *track, int loops, bool haltWhenExhausted,
               std::int64_t startFrame = 0) {
  const SDL_PropertiesID options = SDL_CreateProperties();
  SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, loops);
  SDL_SetBooleanProperty(options, MIX_PROP_PLAY_HALT_WHEN_EXHAUSTED_BOOLEAN,
                         haltWhenExhausted);
  SDL_SetNumberProperty(options, MIX_PROP_PLAY_START_FRAME_NUMBER, startFrame);
  const bool played = MIX_PlayTrack(track, options);
  SDL_DestroyProperties(options);
  return played;
}

void fillResampler(PlaybackState &playback, int neededBytes,
                   std::vector<float> &scratch) {
  const int chunkBytes = decodeChunkFrames * frameBytes;
  scratch.resize(
      static_cast<std::size_t>(chunkBytes / static_cast<int>(sizeof(float))));

  while (!playback.sourceEnded &&
         SDL_GetAudioStreamAvailable(playback.resampler) < neededBytes) {
    // トラックは1つのみ
    const int generated =
        MIX_Generate(playback.decoder, scratch.data(), chunkBytes);
    if (generated > 0) {
      SDL_PutAudioStreamData(playback.resampler, scratch.data(), generated);
      playback.decodedFrames += generated / frameBytes;
    }
    if (generated >= chunkBytes) {
      continue;
    }

    // つなぎ目の無音防止
    if (playback.loop && playback.decodedFrames > 0 &&
        playTrack(playback.source, 0, true)) {
      playback.decodedFrames = 0;
    } else {
      playback.sourceEnded = true;
      SDL_FlushAudioStream(playback.resampler); // 残りの回収
    }
  }
}

double speedRatioOf(const MixSettings &playback, const MixSettings &channel) {
  constexpr double minRatio = minRatePercent / 100.0;
  constexpr double maxRatio = maxRatePercent / 100.0;
  return std::clamp(playback.speed / 100.0 * (channel.speed / 100.0), minRatio,
                    maxRatio);
}

double pitchOf(const MixSettings &playback, const MixSettings &channel) {
  return playback.pitch / 100.0 * (channel.pitch / 100.0);
}

// .keepPitch()の補正倍率
double compensationOf(const MixSettings &playback, const MixSettings &channel) {
  double compensation = 1.0;
  if (playback.keepPitch) {
    compensation /= playback.speed / 100.0;
  }
  if (channel.keepPitch) {
    compensation /= channel.speed / 100.0;
  }
  return compensation;
}

void applySpeed(PlaybackState &playback, double ratio) {
  // 丸め誤差対策
  constexpr float minRatio = static_cast<float>(minRatePercent / 100.0);
  constexpr float maxRatio = static_cast<float>(maxRatePercent / 100.0);
  const float value = std::clamp(static_cast<float>(ratio), minRatio, maxRatio);
  if (value != playback.resamplerRatio) {
    SDL_SetAudioStreamFrequencyRatio(playback.resampler, value);
    playback.resamplerRatio = value;
  }
}

// 不足分は無音
void pullConverted(PlaybackState &playback, int frames, std::vector<float> &to,
                   std::vector<float> &scratch) {
  const int neededBytes = frames * frameBytes;
  fillResampler(playback, neededBytes, scratch);
  to.assign(static_cast<std::size_t>(frames) * outputChannels, 0.0f);
  const int gotBytes =
      SDL_GetAudioStreamData(playback.resampler, to.data(), neededBytes);
  if (gotBytes > 0) {
    playback.pendingFrames += gotBytes / frameBytes;
  }
}

// 秒(不明なら負)
double durationOf(const PlaybackState &playback) {
  const SoundFile &file = *playback.file;
  return file.frames < 0 ? -1.0
                         : static_cast<double>(file.frames) / file.frequency;
}

void advancePosition(PlaybackState &playback, int frames) {
  playback.position +=
      frames * static_cast<double>(playback.resamplerRatio) / outputFrequency;
  const double duration = durationOf(playback);
  if (duration <= 0.0) {
    return;
  }
  if (playback.loop) {
    playback.position = std::fmod(playback.position, duration);
  } else {
    playback.position = (std::min)(playback.position, duration);
  }
}

// progressは周期内の割合
struct Rates {
  double speedStart;
  double speedEnd;
  double pitchStart;
  double pitchEnd;
  double compensationStart;
  double compensationEnd;

  [[nodiscard]] double speedAt(double progress) const {
    return speedStart + (speedEnd - speedStart) * progress;
  }

  [[nodiscard]] double pitchAt(double progress) const {
    return pitchStart + (pitchEnd - pitchStart) * progress;
  }

  [[nodiscard]] double compensationAt(double progress) const {
    return compensationStart + (compensationEnd - compensationStart) * progress;
  }
};

// PitchStageの遅延の補正
void prime(PlaybackState &playback, double speed, double pitch,
           double compensation, Engine &state) {
  playback.primed = true;
  applySpeed(playback, speed);
  pullConverted(playback, PitchStage::delayFrames, state.converted,
                state.scratch);
  state.discarded.resize(state.converted.size());
  playback.pitchStage.process(state.converted.data(), state.discarded.data(),
                              PitchStage::delayFrames, pitch, compensation);
}

// framesは周期全体の長さ
void renderRange(PlaybackState &playback, int from, int to, int frames,
                 const Rates &rates, bool advance, Engine &state) {
  for (int done = from; done < to;) {
    const int count = (std::min)(controlFrames, to - done);
    const double progress = static_cast<double>(done + count) / frames;
    applySpeed(playback, rates.speedAt(progress));
    pullConverted(playback, count, state.converted, state.scratch);
    float *out =
        playback.cycle.data() + static_cast<std::size_t>(done) * outputChannels;
    playback.pitchStage.process(state.converted.data(), out, count,
                                rates.pitchAt(progress),
                                rates.compensationAt(progress));

    // 終端の無音は対象外
    playback.pendingFrames =
        (std::max)(std::int64_t{0}, playback.pendingFrames - count);
    if (advance) {
      advancePosition(playback, count);
    }
    done += count;
  }
}

void applySeek(PlaybackState &playback) {
  playback.seekPending = false;
  SDL_ClearAudioStream(playback.resampler);
  playback.pitchStage.reset();
  playback.primed = false;
  playback.pendingFrames = 0;

  const SoundFile &file = *playback.file;
  const double duration = durationOf(playback);
  if (!playback.loop && duration >= 0.0 && playback.position >= duration) {
    playback.sourceEnded = true;
    return;
  }

  std::int64_t startFrame = std::llround(playback.position * file.frequency);
  if (file.frames > 0) {
    startFrame = (std::min)(startFrame, file.frames - 1);
  }
  if (!playTrack(playback.source, 0, true, startFrame)) {
    logError("MIX_PlayTrack");
    playback.sourceEnded = true;
    return;
  }
  playback.sourceEnded = false;

  playback.decodedFrames = startFrame; // シーク分を含む
}

// 1フレームごとにtargetへ1ずつ変化
void applyRamp(std::vector<float> &samples, int from, int to, int &level,
               int target, int length) {
  for (int frame = from; frame < to; ++frame) {
    if (level < target) {
      ++level;
    } else if (level > target) {
      --level;
    }
    const double gain = static_cast<double>(level) / length;
    for (int channel = 0; channel < outputChannels; ++channel) {
      float &sample =
          samples[static_cast<std::size_t>(frame) * outputChannels + channel];
      sample = static_cast<float>(sample * gain);
    }
  }
}

// 倍率は前の周期から補間
void renderCycle(PlaybackState &playback, int frames, double speedEnd,
                 double pitchEnd, double compensationEnd, bool advance,
                 Engine &state) {
  const Rates rates{
      .speedStart =
          playback.appliedSpeed < 0.0 ? speedEnd : playback.appliedSpeed,
      .speedEnd = speedEnd,
      .pitchStart =
          playback.appliedPitch < 0.0 ? pitchEnd : playback.appliedPitch,
      .pitchEnd = pitchEnd,
      .compensationStart = playback.appliedCompensation < 0.0
                               ? compensationEnd
                               : playback.appliedCompensation,
      .compensationEnd = compensationEnd,
  };
  playback.appliedSpeed = speedEnd;
  playback.appliedPitch = pitchEnd;
  playback.appliedCompensation = compensationEnd;
  playback.cycle.resize(static_cast<std::size_t>(frames) * outputChannels);

  const bool silentBefore = playback.outputLevel == 0; // 一時停止のフェード済み

  int done = 0;
  if (playback.seekPending) {
    // シーク前のフェードアウト
    const bool fadeOut =
        playback.renderedLastCycle && playback.primed && !silentBefore;
    if (fadeOut) {
      done = (std::min)(playback.seekLevel, frames);
      renderRange(playback, 0, done, frames, rates, false, state);
      applyRamp(playback.cycle, 0, done, playback.seekLevel, 0, seekFadeFrames);
    }

    if (!fadeOut || playback.seekLevel == 0) {
      applySeek(playback);
      if constexpr (fadeEnabled) {
        playback.seekLevel = silentBefore ? seekFadeFrames : 0;
      } else {
        playback.seekLevel = fadeOut ? 0 : seekFadeFrames;
      }
    } else {
      return; // フェードアウトの途中
    }
  }

  if (!playback.primed) {
    const double progress = static_cast<double>(done) / frames;
    prime(playback, rates.speedAt(progress), rates.pitchAt(progress),
          rates.compensationAt(progress), state);
  }
  renderRange(playback, done, frames, frames, rates, advance, state);

  if (playback.seekLevel < seekFadeFrames) { // シーク後のフェードイン
    applyRamp(playback.cycle, done, frames, playback.seekLevel, seekFadeFrames,
              seekFadeFrames);
  }
}

bool isDrained(const PlaybackState &playback) {
  return playback.sourceEnded && playback.pendingFrames == 0 &&
         SDL_GetAudioStreamAvailable(playback.resampler) <= 0;
}

// 倍率は前の周期から補間
void addWithGain(std::vector<float> &to, const std::vector<float> &from,
                 double &appliedGain, double endGain, int frames) {
  const double startGain = appliedGain < 0.0 ? endGain : appliedGain;
  appliedGain = endGain;
  for (int frame = 0; frame < frames; ++frame) {
    const double gain =
        startGain + (endGain - startGain) * (frame + 1) / frames;
    for (int channel = 0; channel < outputChannels; ++channel) {
      const std::size_t at =
          static_cast<std::size_t>(frame) * outputChannels + channel;
      to[at] += static_cast<float>(from[at] * gain);
    }
  }
}

void mixPlayback(PlaybackState &playback, ChannelState &channel, int frames,
                 bool stopping, Engine &state) {
  const bool fadingOut = stopping || playback.paused;
  renderCycle(
      playback, frames, speedRatioOf(playback.settings, channel.settings),
      pitchOf(playback.settings, channel.settings),
      compensationOf(playback.settings, channel.settings), !fadingOut, state);
  playback.renderedLastCycle = true;
  if (playback.paused) {
    playback.renderedWhilePaused = true;
  }
  playback.effects.process(playback.cycle.data(), frames, playback.settings);

  if constexpr (fadeEnabled) {
    const int target = fadingOut ? 0 : fadeFrames;
    if (playback.outputLevel != fadeFrames || target != fadeFrames) {
      applyRamp(playback.cycle, 0, frames, playback.outputLevel, target,
                fadeFrames);
    }
  }
  addWithGain(channel.mixed, playback.cycle, playback.appliedGain,
              gainOf(playback.settings), frames);
}

void mixStopping(int frames, Engine &state) {
  for (StoppingPlayback &stopping : state.stopping) {
    const std::shared_ptr<ChannelState> channel = stopping.channel.lock();
    if (channel != nullptr) {
      mixPlayback(*stopping.playback, *channel, frames, true, state);
    }
    if (channel == nullptr || stopping.playback->outputLevel == 0) {
      stopping.playback.reset();
    }
  }
  std::erase_if(state.stopping, [](const StoppingPlayback &stopping) {
    return stopping.playback == nullptr;
  });
}

int nextCycleFrames(Engine &state) {
  const int fps = clockFps() > 0 ? clockFps() : 30;
  state.frameRemainder += outputFrequency;
  const int frames = state.frameRemainder / fps;
  state.frameRemainder %= fps;
  return frames;
}

void closeOutputDevice() {
  Engine &state = engine();
  if (state.device != nullptr) {
    SDL_DestroyAudioStream(state.device);
    state.device = nullptr;
  }
  if (state.audioSubsystemInitialized) {
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    state.audioSubsystemInitialized = false;
  }
}

// 生成結果には影響なし
void sendToDevice(Engine &state, std::span<const float> samples) {
  if (state.device == nullptr || samples.empty()) {
    return;
  }

  const int cycleBytes = static_cast<int>(samples.size_bytes());
  const int targetBytes = (std::max)(cycleBytes * targetQueuedCycles,
                                     minTargetQueuedFrames * frameBytes);
  int queued = SDL_GetAudioStreamQueued(state.device);

  if (queued > targetBytes * maxQueuedTargets) {
    SDL_ClearAudioStream(state.device);
    queued = 0;
  }

  // 途切れ防止
  if (queued < emptyQueuedFrames * frameBytes) {
    const int silenceBytes = targetBytes - cycleBytes;
    state.scratch.assign(static_cast<std::size_t>(silenceBytes) / sizeof(float),
                         0.0f);
    SDL_PutAudioStreamData(state.device, state.scratch.data(), silenceBytes);
    state.averageQueuedBytes = -1.0;
  }

  SDL_PutAudioStreamData(state.device, samples.data(), cycleBytes);

  const double queuedNow = SDL_GetAudioStreamQueued(state.device);
  state.averageQueuedBytes =
      state.averageQueuedBytes < 0.0
          ? queuedNow
          : state.averageQueuedBytes * 0.95 + queuedNow * 0.05;
  const double target = targetBytes;
  const double adjust =
      std::clamp((state.averageQueuedBytes - target) / target * rateAdjustGain,
                 -maxRateAdjust, maxRateAdjust);
  SDL_SetAudioStreamFrequencyRatio(state.device,
                                   static_cast<float>(1.0 + adjust));
}
} // namespace

SoundFile::SoundFile(std::filesystem::path writtenPath,
                     std::filesystem::path sourceDirectory,
                     const Internal::EmbeddedAsset *embedded)
    : writtenPath(std::move(writtenPath)),
      sourceDirectory(std::move(sourceDirectory)), embedded(embedded) {}

SoundFile::~SoundFile() {
  if (audio != nullptr) {
    MIX_DestroyAudio(audio);
  }
}

MixSettings::MixSettings()
    : volumeTransition(limitedHandlers(volume, 0.0, 100.0)),
      speedTransition(limitedHandlers(speed, minRatePercent, maxRatePercent)),
      pitchTransition(limitedHandlers(pitch, minRatePercent, maxRatePercent)),
      panTransition(limitedHandlers(pan, minPan, maxPan)),
      // 無効時は端の値から開始
      lowPassTransition(filterHandlers(lowPass, maxFilterHertz)),
      highPassTransition(filterHandlers(highPass, minFilterHertz)),
      delayTimeTransition(
          limitedHandlers(delayTime, minDelaySeconds, maxDelaySeconds)),
      delayFeedbackTransition(limitedHandlers(delayFeedback, 0.0, 100.0)),
      reverbSizeTransition(limitedHandlers(reverbSize, 0.0, 100.0)),
      reverbMixTransition(limitedHandlers(reverbMix, 0.0, 100.0)) {}

void copyMixSettings(const MixSettings &from, MixSettings &to) {
  to.volume = from.volume;
  to.speed = from.speed;
  to.pitch = from.pitch;
  to.muted = from.muted;
  to.keepPitch = from.keepPitch;
  to.pan = from.pan;
  to.lowPass = from.lowPass;
  to.highPass = from.highPass;
  to.delayTime = from.delayTime;
  to.delayFeedback = from.delayFeedback;
  to.reverbSize = from.reverbSize;
  to.reverbMix = from.reverbMix;

  // 値のコピー後に限る
  to.volumeTransition.follow(from.volumeTransition);
  to.speedTransition.follow(from.speedTransition);
  to.pitchTransition.follow(from.pitchTransition);
  to.panTransition.follow(from.panTransition);
  to.lowPassTransition.follow(from.lowPassTransition);
  to.highPassTransition.follow(from.highPassTransition);
  to.delayTimeTransition.follow(from.delayTimeTransition);
  to.delayFeedbackTransition.follow(from.delayFeedbackTransition);
  to.reverbSizeTransition.follow(from.reverbSizeTransition);
  to.reverbMixTransition.follow(from.reverbMixTransition);
}

double gainOf(const MixSettings &settings) {
  return settings.muted ? 0.0 : settings.volume / 100.0;
}

bool clampRate(double &percent, bool &warned,
               [[maybe_unused]] const char *where) {
  if (percent >= minRatePercent && percent <= maxRatePercent) { // NaNはfalse
    return true;
  }
#ifndef NDEBUG
  if (!warned) {
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s(%g%%) needs 1 to 10000%%",
                where, percent);
  }
#endif
  warned = true;
  if (!std::isfinite(percent)) {
    return false;
  }
  percent = std::clamp(percent, minRatePercent, maxRatePercent);
  return true;
}

bool clampToRange(double &value, double min, double max, bool &warned,
                  [[maybe_unused]] const char *where,
                  [[maybe_unused]] const char *unit) {
  if (value >= min && value <= max) { // NaNはfalse
    return true;
  }
#ifndef NDEBUG
  if (!warned) {
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s(%g%s) needs %g to %g%s",
                where, value, unit, min, max, unit);
  }
#endif
  warned = true;
  if (!std::isfinite(value)) {
    return false;
  }
  value = std::clamp(value, min, max);
  return true;
}

// SDL3の使用禁止(初期化順対策)
ChannelState::ChannelState(const Window &window)
    : window(&window), effects(outputFrequency) {
  channels().push_back(this);
}

ChannelState::~ChannelState() { std::erase(channels(), this); }

PlaybackState::PlaybackState(std::shared_ptr<const SoundFile> file)
    : file(std::move(file)), effects(outputFrequency) {}

PlaybackState::~PlaybackState() {
  if (resampler != nullptr) {
    SDL_DestroyAudioStream(resampler);
  }
  if (decoder != nullptr) {
    MIX_DestroyMixer(decoder); // トラックも破棄
  }
}

AudioState::AudioState(Channel &channel, std::shared_ptr<SoundFile> file)
    : channel(&channel), file(std::move(file)) {
  audios().push_back(this);
}

AudioState::~AudioState() {
  std::erase(audios(), this);
  if (audios().empty()) {
    // フェードアウト中の音も破棄
    playbacks.clear();
    engine().stopping.clear();
    closeOutputDevice();
    return;
  }

  for (auto &[id, playback] : playbacks) {
    stopPlayback(std::move(playback), channelState);
  }
  playbacks.clear();
}

bool loadSoundFile(SoundFile &file) {
  if (file.audio != nullptr) {
    return true;
  }
  if (file.loadAttempted) {
    return false;
  }
  file.loadAttempted = true;

  if (!initMixerLibrary()) {
    return false;
  }

  // streamの解放はSDL3_mixer
  std::string resolved;
  SDL_IOStream *stream = openAsset(file.embedded, file.writtenPath,
                                   file.sourceDirectory, resolved);
  file.audio = stream == nullptr
                   ? nullptr
                   : MIX_LoadAudio_IO(nullptr, stream, false, true);
  if (file.audio == nullptr) {
    warnLoadFailed("Teller::Audio", resolved, SDL_GetError());
    return false;
  }

  SDL_AudioSpec spec;
  if (!MIX_GetAudioFormat(file.audio, &spec)) {
    warnLoadFailed("Teller::Audio", resolved, SDL_GetError());
    MIX_DestroyAudio(file.audio);
    file.audio = nullptr;
    return false;
  }
  file.frequency = spec.freq;

  const Sint64 duration = MIX_GetAudioDuration(file.audio);
  file.frames = duration >= 0 ? duration : -1;
  return true;
}

std::unique_ptr<PlaybackState>
createPlayback(const std::shared_ptr<const SoundFile> &file) {
  auto playback = std::make_unique<PlaybackState>(file);
  // SDL3_mixerの周波数変換の回避(無音と欠け)
  const SDL_AudioSpec decodeSpec{SDL_AUDIO_F32, outputChannels,
                                 file->frequency};

  playback->decoder = MIX_CreateMixer(&decodeSpec);
  if (playback->decoder == nullptr) {
    logError("MIX_CreateMixer");
    return nullptr;
  }
  playback->source = MIX_CreateTrack(playback->decoder);
  if (playback->source == nullptr ||
      !MIX_SetTrackAudio(playback->source, file->audio)) {
    logError("MIX_SetTrackAudio");
    return nullptr;
  }

  playback->resampler = createStream(decodeSpec, outputSpec);
  if (playback->resampler == nullptr) {
    logError("SDL_CreateAudioStream");
    return nullptr;
  }

  // ループはfillResampler()
  if (!playTrack(playback->source, 0, true)) {
    logError("MIX_PlayTrack");
    return nullptr;
  }
  return playback;
}

void seekPlayback(PlaybackState &playback, double seconds) {
  const double duration = durationOf(playback);
  double target = playback.position + seconds;
  if (playback.loop && duration > 0.0) {
    target = std::fmod(target, duration);
    if (target < 0.0) {
      target += duration;
    }
    if (target >= duration) { // 丸め誤差対策
      target = 0.0;
    }
  } else {
    target = (std::max)(target, 0.0);
    if (duration >= 0.0) {
      target = (std::min)(target, duration);
    }
  }
  playback.position = target;
  playback.seekPending = true;
}

void stopPlayback(std::unique_ptr<PlaybackState> playback,
                  const std::weak_ptr<ChannelState> &channel) {
  const bool audible = playback->renderedLastCycle && playback->outputLevel > 0;
  if (fadeEnabled && audible && !channel.expired()) {
    engine().stopping.push_back({std::move(playback), channel});
  }
}

void resumePlayback(PlaybackState &playback) {
  if (!playback.paused) {
    return;
  }
  playback.paused = false;

  if (playback.renderedWhilePaused) { // 停止位置への復帰
    playback.seekPending = true;
    playback.renderedWhilePaused = false;
  }
}

void openOutputDevice() {
  Engine &state = engine();
  if (state.device != nullptr) {
    return;
  }

  if (!state.audioSubsystemInitialized) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
      logError("SDL_InitSubSystem");
      return;
    }
    state.audioSubsystemInitialized = true;
  }

  state.device = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                           &outputSpec, nullptr, nullptr);
  if (state.device == nullptr) {
    logError("SDL_OpenAudioDeviceStream");
    return;
  }
  state.averageQueuedBytes = -1.0;

  SDL_ResumeAudioStreamDevice(state.device); // 初期状態は一時停止
}

std::span<const float> generateAudioCycle(int frames) {
  Engine &state = engine();
  const std::size_t samples =
      frames > 0 ? static_cast<std::size_t>(frames) * outputChannels : 0;
  state.mixed.assign(samples, 0.0f);
  if (frames <= 0) {
    return state.mixed;
  }

  for (ChannelState *channel : channels()) {
    channel->mixed.assign(samples, 0.0f);
  }

  for (AudioState *audio : audios()) {
    if (audio->playbacks.empty()) {
      continue;
    }

    const std::shared_ptr<ChannelState> channel = audio->channelState.lock();
    if (channel == nullptr) {
      audio->playbacks.clear();
      continue;
    }

    for (const auto &[id, playback] : audio->playbacks) {
      if (playback->paused && (!fadeEnabled || playback->outputLevel == 0)) {
        playback->renderedLastCycle = false;
        continue;
      }
      mixPlayback(*playback, *channel, frames, false, state);
    }

    // シーク待ちを除外
    std::erase_if(audio->playbacks, [](const auto &entry) {
      const PlaybackState &playback = *entry.second;
      return !playback.paused && !playback.seekPending && isDrained(playback) &&
             !playback.effects.hasTail();
    });
  }

  mixStopping(frames, state);

  // 残響の出力
  for (ChannelState *channel : channels()) {
    channel->effects.process(channel->mixed.data(), frames, channel->settings);
    addWithGain(state.mixed, channel->mixed, channel->appliedGain,
                gainOf(channel->settings), frames);
  }
  return state.mixed;
}

void deliverAudio() {
  Engine &state = engine();
  const std::span<const float> samples =
      generateAudioCycle(nextCycleFrames(state));
  sendToDevice(state, samples);
}

void stopWindowAudio(const Window *window) {
  for (AudioState *audio : audios()) {
    const std::shared_ptr<ChannelState> channel = audio->channelState.lock();
    if (channel != nullptr && channel->window == window) {
      for (auto &[id, playback] : audio->playbacks) {
        stopPlayback(std::move(playback), channel);
      }
      audio->playbacks.clear();
    }
  }
}

void disconnectChannels(const Window *window) {
  for (ChannelState *channel : channels()) {
    if (channel->window == window) {
      channel->window = nullptr;
    }
  }
}
} // namespace Teller::Internal
