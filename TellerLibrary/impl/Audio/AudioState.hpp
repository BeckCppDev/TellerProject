#pragma once

#include <Teller/Audio/Audio.hpp>
#include <Teller/Audio/Channel.hpp>

#include <Audio/EffectStage.hpp>
#include <Audio/PitchStage.hpp>
#include <Smooth/Transition.hpp>

#include <SDL3/SDL.h>
#include <SDL3_mixer/SDL_mixer.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <vector>

// 停止・再開・シーク時の約10msのフェード
// ライブラリのビルド時に確定
#ifndef USE_TELLER_AUDIO_FADE
#define USE_TELLER_AUDIO_FADE true
#endif

namespace Teller::Internal {
inline constexpr bool fadeEnabled = USE_TELLER_AUDIO_FADE;
inline constexpr int fadeFrames = 480; // 48000Hzで10ms
inline constexpr int seekFadeFrames = fadeEnabled ? fadeFrames : 128;

// Audioのコピーと再生で共有
struct SoundFile {
  SoundFile(std::filesystem::path writtenPath,
            std::filesystem::path sourceDirectory,
            const Internal::EmbeddedAsset *embedded);
  ~SoundFile();

  SoundFile(const SoundFile &) = delete;
  SoundFile &operator=(const SoundFile &) = delete;

  std::filesystem::path writtenPath;
  std::filesystem::path sourceDirectory; // writtenPathの記述元
  const Internal::EmbeddedAsset *embedded;
  MIX_Audio *audio = nullptr;
  int frequency = 0;
  std::int64_t frames = -1; // 不明なら負
  bool loadAttempted = false;
};

// チャンネルと再生の共通設定
struct MixSettings {
  MixSettings();

  MixSettings(const MixSettings &) = delete;
  MixSettings &operator=(const MixSettings &) = delete;

  double volume = 100.0; // 0〜100
  double speed = 100.0;  // %
  double pitch = 100.0;  // %
  bool muted = false;
  bool keepPitch = false;
  double pan = 0.0;           // -100〜100
  double lowPass = 0.0;       // Hz(0なら無効)
  double highPass = 0.0;      // Hz(0なら無効)
  double delayTime = 0.3;     // 秒
  double delayFeedback = 0.0; // %
  double reverbSize = 50.0;   // %
  double reverbMix = 0.0;     // %

  // 宣言順の変更禁止(上の値を参照)
  Transition volumeTransition;
  Transition speedTransition;
  Transition pitchTransition;
  Transition panTransition;
  Transition lowPassTransition;
  Transition highPassTransition;
  Transition delayTimeTransition;
  Transition delayFeedbackTransition;
  Transition reverbSizeTransition;
  Transition reverbMixTransition;
};

// .smooth()の途中経過も対象
void copyMixSettings(const MixSettings &from, MixSettings &to);

[[nodiscard]] double gainOf(const MixSettings &settings);

// SDL_SetAudioStreamFrequencyRatio()の範囲
inline constexpr double minRatePercent = 1.0;
inline constexpr double maxRatePercent = 10000.0;

// 範囲外は警告して端の値に変更(NaNと無限大はfalse)
// whereは警告の関数名
[[nodiscard]] bool clampRate(double &percent, bool &warned, const char *where);

inline constexpr double minPan = -100.0;
inline constexpr double maxPan = 100.0;

// LowPassとHighPassの範囲
inline constexpr double minFilterHertz = 20.0;
inline constexpr double maxFilterHertz = 20000.0;

inline constexpr double minDelaySeconds = 0.001;
inline constexpr double maxDelaySeconds = 5.0;

// unitは警告の単位
[[nodiscard]] bool clampToRange(double &value, double min, double max,
                                bool &warned, const char *where,
                                const char *unit);

struct ChannelState {
  explicit ChannelState(const Window &window);
  ~ChannelState();

  ChannelState(const ChannelState &) = delete;
  ChannelState &operator=(const ChannelState &) = delete;

  const Window *window; // 破棄後はnullptr
  MixSettings settings;
  double appliedGain = -1.0; // 前の周期の倍率(初回は負)
  std::vector<float> mixed;  // 1周期分の合計
  EffectStage effects;
};

// 再生中の音1つ
struct PlaybackState {
  explicit PlaybackState(std::shared_ptr<const SoundFile> file);
  ~PlaybackState();

  PlaybackState(const PlaybackState &) = delete;
  PlaybackState &operator=(const PlaybackState &) = delete;

  std::shared_ptr<const SoundFile> file;

  // 周波数はファイルと同じ
  MIX_Mixer *decoder = nullptr;
  MIX_Track *source = nullptr;

  // 48000Hzと速度の変換
  SDL_AudioStream *resampler = nullptr;
  float resamplerRatio = 1.0f; // 適用済みの速度

  PitchStage pitchStage;
  EffectStage effects;

  // 遅延の補正済み
  bool primed = false;

  // 未出力のフレーム数(終端の無音を除く)
  std::int64_t pendingFrames = 0;

  // 前の周期の倍率(初回は負)
  double appliedSpeed = -1.0;
  double appliedPitch = -1.0;
  double appliedCompensation = -1.0; // .keepPitch()の補正倍率

  std::vector<float> cycle; // 1周期分の音

  // 現在の周回のデコード量(0ならループ停止)
  std::int64_t decodedFrames = 0;
  bool sourceEnded = false; // デコード完了

  bool paused = false;
  bool loop = false;

  double position = 0.0;    // ファイル内の秒数
  bool seekPending = false; // シーク待ち
  bool renderedLastCycle = false;

  // フェードの分子(エフェクト前: seekLevel / 後: outputLevel)
  int seekLevel = seekFadeFrames;
  int outputLevel = fadeFrames;

  // pause()後のフェード済み
  bool renderedWhilePaused = false;

  MixSettings settings;
  double appliedGain = -1.0; // 前の周期の倍率(初回は負)
};

struct AudioState {
  AudioState(Channel &channel, std::shared_ptr<SoundFile> file);
  ~AudioState();

  AudioState(const AudioState &) = delete;
  AudioState &operator=(const AudioState &) = delete;

  // 初回のplay()まで参照禁止(初期化順対策)
  Channel *channel;
  bool channelResolved = false;
  std::weak_ptr<ChannelState> channelState;

  std::shared_ptr<SoundFile> file;

  // 次回再生分の設定
  MixSettings settings;
  bool loop = false;

  std::map<int, std::unique_ptr<PlaybackState>> playbacks;
  int nextId = 0;
};

// 読み込みは1回のみ
bool loadSoundFile(SoundFile &file);

[[nodiscard]] std::unique_ptr<PlaybackState>
createPlayback(const std::shared_ptr<const SoundFile> &file);

// シークの反映は次の音声生成時
void seekPlayback(PlaybackState &playback, double seconds);

// フェードアウト後に破棄
void stopPlayback(std::unique_ptr<PlaybackState> playback,
                  const std::weak_ptr<ChannelState> &channel);

void resumePlayback(PlaybackState &playback);

// 失敗しても音声生成は継続
void openOutputDevice();
} // namespace Teller::Internal
