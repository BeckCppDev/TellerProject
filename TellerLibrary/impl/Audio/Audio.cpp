#include <Teller/Audio/Audio.hpp>
#include <Teller/Audio/Channel.hpp>

#include <Asset/AssetFiles.hpp>
#include <Audio/AudioState.hpp>
#include <Units/OctavesToPercent.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace Teller::Internal
{
  namespace
  {
    // Audioと、[]で番号を付けたPlayingAudioの同じ名前の関数で共有し、理由ごとに1回だけ警告する
    struct Warned
    {
      bool invalidId = false;
      bool outOfRange = false;
    };

    // resultは警告の文に入れる結果
    void warnInvalidId([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] int id, [[maybe_unused]] const char* result)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Audio: %s() was given the number %d, which is not playing now, so %s", function, id, result);
#endif
    }

    Warned stopWarned;
    Warned pauseWarned;
    Warned resumeWarned;
    Warned volumeWarned;
    Warned muteWarned;
    Warned loopWarned;
    Warned speedWarned;
    Warned pitchWarned;
    Warned panWarned;
    Warned lowPassWarned;
    Warned highPassWarned;
    Warned delayTimeWarned;
    Warned delayFeedbackWarned;
    Warned reverbSizeWarned;
    Warned reverbMixWarned;
    Warned seekWarned;
    Warned positionWarned;

    // 使えない番号は警告を出してnullptrを返す
    PlaybackState* findOrWarn(const AudioState& state, int id, Warned& warned, const char* function, const char* result)
    {
      const auto found = state.playbacks.find(id);
      if (found == state.playbacks.end())
      {
        warnInvalidId(warned.invalidId, function, id, result);
        return nullptr;
      }
      return found->second.get();
    }

    // 0〜100の外の値、NaN、無限大は警告を出してfalseを返す
    bool acceptsVolume(double percent)
    {
      // NaNも弾くよう、範囲内かどうかを否定する形で比べる
      if (percent >= 0.0 && percent <= 100.0)
      {
        return true;
      }
#ifndef NDEBUG
      if (!volumeWarned.outOfRange)
      {
        volumeWarned.outOfRange = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Audio: setVolume() needs a value from 0 to 100, but %g was given, so nothing is changed", percent);
      }
#endif
      return false;
    }

    // NaNと無限大は警告を出してfalseを返す
    bool acceptsSeek(double seconds)
    {
      if (std::isfinite(seconds))
      {
        return true;
      }
#ifndef NDEBUG
      if (!seekWarned.outOfRange)
      {
        seekWarned.outOfRange = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Audio: seek() needs a finite time, but %g was given, so nothing is changed", seconds);
      }
#endif
      return false;
    }

    Change noChange()
    {
      return Change(std::vector<Transition*>{}, 0.0);
    }

    SpeedChange noSpeedChange()
    {
      return SpeedChange(std::vector<Transition*>{}, std::vector<bool*>{}, 0.0);
    }

    // これから鳴らすものと鳴っている全ての再生から、memberのTransitionを集める
    std::vector<Transition*> transitionsOf(AudioState& state, Transition MixSettings::* member)
    {
      std::vector<Transition*> transitions;
      transitions.reserve(state.playbacks.size() + 1);
      transitions.push_back(&(state.settings.*member));
      for (const auto& [id, playback] : state.playbacks)
      {
        transitions.push_back(&(playback->settings.*member));
      }
      return transitions;
    }

    std::shared_ptr<SoundFile> makeFile(const AssetPath& path)
    {
      // 実行ファイルの隣になければ、パスを書いたcppのフォルダから探す
      const std::filesystem::path sourceDirectory = toPath(path.location().file_name()).parent_path();
      return std::make_shared<SoundFile>(toPath(path.path()), sourceDirectory);
    }

    // otherのチャンネルと、これから鳴らすものの設定をstateへ写す
    void copyBase(const AudioState& other, AudioState& state)
    {
      state.channel = other.channel;
      state.channelResolved = other.channelResolved;
      state.channelState = other.channelState;
      state.file = other.file;
      copyMixSettings(other.settings, state.settings);
      state.loop = other.loop;
    }
  }
}

namespace Teller
{
  Audio::Audio(Channel& channel, AssetPath path)
    : state_(std::make_unique<Internal::AudioState>(channel, Internal::makeFile(path)))
  {
  }

  Audio::~Audio() = default;

  // 読み込んだ音はコピー元と共有する
  Audio::Audio(const Audio& other)
    : state_(std::make_unique<Internal::AudioState>(*other.state_->channel, other.state_->file))
  {
    Internal::copyBase(*other.state_, *state_);
  }

  Audio& Audio::operator=(const Audio& other)
  {
    if (this == &other)
    {
      return *this;
    }

    // std::vectorなどは、移動した後の元の変数にも代入する
    if (state_ == nullptr)
    {
      state_ = std::make_unique<Internal::AudioState>(*other.state_->channel, other.state_->file);
    }
    else
    {
      // 代入される側の鳴っている音も絞って止める
      // 派生クラスのstop()を呼ばないよう、仮想関数を通さない
      for (auto& [id, playback] : state_->playbacks)
      {
        Internal::stopPlayback(std::move(playback), state_->channelState);
      }
      state_->playbacks.clear();
    }
    Internal::copyBase(*other.state_, *state_);
    return *this;
  }

  Audio::Audio(Audio&& other) noexcept = default;

  Audio& Audio::operator=(Audio&& other) noexcept
  {
    if (this == &other)
    {
      return *this;
    }

    // 代入される側が使った番号を、移した後に使い回さない
    const int nextId = state_ == nullptr ? 0 : state_->nextId;

    // 古い状態は鳴っている音ごと消える
    state_ = std::move(other.state_);
    if (state_ != nullptr)
    {
      state_->nextId = (std::max)(state_->nextId, nextId);
    }
    return *this;
  }

  int Audio::play()
  {
    Internal::AudioState& state = *state_;

    if (!state.channelResolved)
    {
      state.channelResolved = true;
      state.channelState = state.channel->state_;
    }
    if (state.channelState.expired())
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Audio: play() failed because its Channel was destroyed");
      }
#endif
      return -1;
    }

    // 警告はloadSoundFile()が1回だけ出す
    if (!Internal::loadSoundFile(*state.file))
    {
      return -1;
    }
    std::unique_ptr<Internal::PlaybackState> playback = Internal::createPlayback(state.file);
    if (playback == nullptr)
    {
      return -1;
    }

    Internal::copyMixSettings(state.settings, playback->settings);
    playback->loop = state.loop;

    Internal::openOutputDevice();
    const int id = state.nextId++;
    state.playbacks.emplace(id, std::move(playback));
    return id;
  }

  void Audio::stop()
  {
    for (auto& [id, playback] : state_->playbacks)
    {
      Internal::stopPlayback(std::move(playback), state_->channelState);
    }
    state_->playbacks.clear();
  }

  void Audio::pause()
  {
    for (const auto& [id, playback] : state_->playbacks)
    {
      playback->paused = true;
    }
  }

  void Audio::resume()
  {
    for (const auto& [id, playback] : state_->playbacks)
    {
      Internal::resumePlayback(*playback);
    }
  }

  void Audio::seek(Seconds time)
  {
    if (!Internal::acceptsSeek(time.value()))
    {
      return;
    }
    for (const auto& [id, playback] : state_->playbacks)
    {
      Internal::seekPlayback(*playback, time.value());
    }
  }

  bool Audio::isPlaying() const
  {
    return !state_->playbacks.empty();
  }

  int Audio::getNextId() const
  {
    return state_->nextId;
  }

  double Audio::getVolume() const
  {
    return state_->settings.volume;
  }

  // .smooth()を付けたときは、それぞれが今の音量から同じ時間をかけて向かう
  Change Audio::setVolume(double percent)
  {
    if (!Internal::acceptsVolume(percent))
    {
      return Internal::noChange();
    }
    std::vector<Internal::Transition*> transitions;
    transitions.reserve(state_->playbacks.size() + 1);
    transitions.push_back(&state_->settings.volumeTransition);
    for (const auto& [id, playback] : state_->playbacks)
    {
      transitions.push_back(&playback->settings.volumeTransition);
    }
    return Change(std::move(transitions), percent);
  }

  bool Audio::isMuted() const
  {
    return state_->settings.muted;
  }

  void Audio::setMute(bool muted)
  {
    state_->settings.muted = muted;
    for (const auto& [id, playback] : state_->playbacks)
    {
      playback->settings.muted = muted;
    }
  }

  bool Audio::isLoop() const
  {
    return state_->loop;
  }

  // 繰り返しは最後までデコードした時点で決めるので、falseにすると今の1回の最後で止まる
  void Audio::setLoop(bool loop)
  {
    state_->loop = loop;
    for (const auto& [id, playback] : state_->playbacks)
    {
      playback->loop = loop;
    }
  }

  double Audio::getSpeed() const
  {
    return state_->settings.speed;
  }

  SpeedChange Audio::setSpeed(double percent)
  {
    if (!Internal::acceptsRate(percent, Internal::speedWarned.outOfRange, "Teller::Audio: setSpeed()"))
    {
      return Internal::noSpeedChange();
    }

    std::vector<Internal::Transition*> transitions;
    std::vector<bool*> keepPitchFlags;
    transitions.reserve(state_->playbacks.size() + 1);
    keepPitchFlags.reserve(state_->playbacks.size() + 1);
    transitions.push_back(&state_->settings.speedTransition);
    keepPitchFlags.push_back(&state_->settings.keepPitch);
    for (const auto& [id, playback] : state_->playbacks)
    {
      transitions.push_back(&playback->settings.speedTransition);
      keepPitchFlags.push_back(&playback->settings.keepPitch);
    }
    return SpeedChange(std::move(transitions), std::move(keepPitchFlags), percent);
  }

  double Audio::getPitch() const
  {
    return state_->settings.pitch;
  }

  Change Audio::setPitch(double percent)
  {
    if (!Internal::acceptsRate(percent, Internal::pitchWarned.outOfRange, "Teller::Audio: setPitch()"))
    {
      return Internal::noChange();
    }
    std::vector<Internal::Transition*> transitions;
    transitions.reserve(state_->playbacks.size() + 1);
    transitions.push_back(&state_->settings.pitchTransition);
    for (const auto& [id, playback] : state_->playbacks)
    {
      transitions.push_back(&playback->settings.pitchTransition);
    }
    return Change(std::move(transitions), percent);
  }

  Change Audio::setPitch(Octaves octaves)
  {
    return setPitch(Internal::percentOf(octaves));
  }

  double Audio::getPan() const
  {
    return state_->settings.pan;
  }

  Change Audio::setPan(double position)
  {
    if (!Internal::acceptsRange(position, Internal::minPan, Internal::maxPan, Internal::panWarned.outOfRange, "Teller::Audio: setPan()", ""))
    {
      return Internal::noChange();
    }
    return Change(Internal::transitionsOf(*state_, &Internal::MixSettings::panTransition), position);
  }

  double Audio::getLowPass() const
  {
    return state_->settings.lowPass;
  }

  Change Audio::setLowPass(double hertz)
  {
    if (!Internal::acceptsRange(hertz, Internal::minFilterHertz, Internal::maxFilterHertz, Internal::lowPassWarned.outOfRange, "Teller::Audio: setLowPass()", " Hz"))
    {
      return Internal::noChange();
    }
    return Change(Internal::transitionsOf(*state_, &Internal::MixSettings::lowPassTransition), hertz);
  }

  // 0にすると外れる
  void Audio::setLowPass(NoLimit)
  {
    for (Internal::Transition* transition : Internal::transitionsOf(*state_, &Internal::MixSettings::lowPassTransition))
    {
      transition->setNow(0.0);
    }
  }

  double Audio::getHighPass() const
  {
    return state_->settings.highPass;
  }

  Change Audio::setHighPass(double hertz)
  {
    if (!Internal::acceptsRange(hertz, Internal::minFilterHertz, Internal::maxFilterHertz, Internal::highPassWarned.outOfRange, "Teller::Audio: setHighPass()", " Hz"))
    {
      return Internal::noChange();
    }
    return Change(Internal::transitionsOf(*state_, &Internal::MixSettings::highPassTransition), hertz);
  }

  void Audio::setHighPass(NoLimit)
  {
    for (Internal::Transition* transition : Internal::transitionsOf(*state_, &Internal::MixSettings::highPassTransition))
    {
      transition->setNow(0.0);
    }
  }

  double Audio::getDelayTime() const
  {
    return state_->settings.delayTime;
  }

  Change Audio::setDelayTime(Milliseconds time)
  {
    if (!Internal::acceptsRange(time.value(), Internal::minDelayMilliseconds, Internal::maxDelayMilliseconds, Internal::delayTimeWarned.outOfRange, "Teller::Audio: setDelayTime()", " ms"))
    {
      return Internal::noChange();
    }
    return Change(Internal::transitionsOf(*state_, &Internal::MixSettings::delayTimeTransition), time.value());
  }

  double Audio::getDelayFeedback() const
  {
    return state_->settings.delayFeedback;
  }

  Change Audio::setDelayFeedback(double percent)
  {
    if (!Internal::acceptsRange(percent, 0.0, 100.0, Internal::delayFeedbackWarned.outOfRange, "Teller::Audio: setDelayFeedback()", ""))
    {
      return Internal::noChange();
    }
    return Change(Internal::transitionsOf(*state_, &Internal::MixSettings::delayFeedbackTransition), percent);
  }

  double Audio::getReverbSize() const
  {
    return state_->settings.reverbSize;
  }

  Change Audio::setReverbSize(double percent)
  {
    if (!Internal::acceptsRange(percent, 0.0, 100.0, Internal::reverbSizeWarned.outOfRange, "Teller::Audio: setReverbSize()", ""))
    {
      return Internal::noChange();
    }
    return Change(Internal::transitionsOf(*state_, &Internal::MixSettings::reverbSizeTransition), percent);
  }

  double Audio::getReverbMix() const
  {
    return state_->settings.reverbMix;
  }

  Change Audio::setReverbMix(double percent)
  {
    if (!Internal::acceptsRange(percent, 0.0, 100.0, Internal::reverbMixWarned.outOfRange, "Teller::Audio: setReverbMix()", ""))
    {
      return Internal::noChange();
    }
    return Change(Internal::transitionsOf(*state_, &Internal::MixSettings::reverbMixTransition), percent);
  }

  // 番号はここでは調べず、PlayingAudioの関数を呼んだときに調べる
  PlayingAudio Audio::operator[](int id)
  {
    return PlayingAudio(state_.get(), id);
  }

  PlayingAudio::PlayingAudio(Internal::AudioState* state, int id) noexcept
    : state_(state)
    , id_(id)
  {
  }

  void PlayingAudio::stop()
  {
    const auto found = state_->playbacks.find(id_);
    if (found == state_->playbacks.end())
    {
      Internal::warnInvalidId(Internal::stopWarned.invalidId, "stop", id_, "nothing is changed");
      return;
    }
    Internal::stopPlayback(std::move(found->second), state_->channelState);
    state_->playbacks.erase(found);
  }

  void PlayingAudio::pause()
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::pauseWarned, "pause", "nothing is changed"))
    {
      playback->paused = true;
    }
  }

  void PlayingAudio::resume()
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::resumeWarned, "resume", "nothing is changed"))
    {
      Internal::resumePlayback(*playback);
    }
  }

  // 番号を調べてから値を調べる
  void PlayingAudio::seek(Seconds time)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::seekWarned, "seek", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsSeek(time.value()))
    {
      return;
    }
    Internal::seekPlayback(*playback, time.value());
  }

  bool PlayingAudio::isPlaying() const
  {
    return state_->playbacks.contains(id_);
  }

  double PlayingAudio::getPosition() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::positionWarned, "getPosition", "0 is returned");
    return playback == nullptr ? 0.0 : playback->position;
  }

  double PlayingAudio::getVolume() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::volumeWarned, "getVolume", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.volume;
  }

  // 番号を調べてから値を調べる
  Change PlayingAudio::setVolume(double percent)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::volumeWarned, "setVolume", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsVolume(percent))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.volumeTransition, percent);
  }

  bool PlayingAudio::isMuted() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::muteWarned, "isMuted", "false is returned");
    return playback != nullptr && playback->settings.muted;
  }

  void PlayingAudio::setMute(bool muted)
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::muteWarned, "setMute", "nothing is changed"))
    {
      playback->settings.muted = muted;
    }
  }

  bool PlayingAudio::isLoop() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::loopWarned, "isLoop", "false is returned");
    return playback != nullptr && playback->loop;
  }

  void PlayingAudio::setLoop(bool loop)
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::loopWarned, "setLoop", "nothing is changed"))
    {
      playback->loop = loop;
    }
  }

  double PlayingAudio::getSpeed() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::speedWarned, "getSpeed", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.speed;
  }

  SpeedChange PlayingAudio::setSpeed(double percent)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::speedWarned, "setSpeed", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsRate(percent, Internal::speedWarned.outOfRange, "Teller::Audio: setSpeed()"))
    {
      return Internal::noSpeedChange();
    }
    return SpeedChange({ &playback->settings.speedTransition }, { &playback->settings.keepPitch }, percent);
  }

  double PlayingAudio::getPitch() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::pitchWarned, "getPitch", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.pitch;
  }

  Change PlayingAudio::setPitch(double percent)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::pitchWarned, "setPitch", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsRate(percent, Internal::pitchWarned.outOfRange, "Teller::Audio: setPitch()"))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.pitchTransition, percent);
  }

  Change PlayingAudio::setPitch(Octaves octaves)
  {
    return setPitch(Internal::percentOf(octaves));
  }

  double PlayingAudio::getPan() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::panWarned, "getPan", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.pan;
  }

  Change PlayingAudio::setPan(double position)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::panWarned, "setPan", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsRange(position, Internal::minPan, Internal::maxPan, Internal::panWarned.outOfRange, "Teller::Audio: setPan()", ""))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.panTransition, position);
  }

  double PlayingAudio::getLowPass() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::lowPassWarned, "getLowPass", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.lowPass;
  }

  Change PlayingAudio::setLowPass(double hertz)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::lowPassWarned, "setLowPass", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsRange(hertz, Internal::minFilterHertz, Internal::maxFilterHertz, Internal::lowPassWarned.outOfRange, "Teller::Audio: setLowPass()", " Hz"))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.lowPassTransition, hertz);
  }

  void PlayingAudio::setLowPass(NoLimit)
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::lowPassWarned, "setLowPass", "nothing is changed"))
    {
      playback->settings.lowPassTransition.setNow(0.0);
    }
  }

  double PlayingAudio::getHighPass() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::highPassWarned, "getHighPass", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.highPass;
  }

  Change PlayingAudio::setHighPass(double hertz)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::highPassWarned, "setHighPass", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsRange(hertz, Internal::minFilterHertz, Internal::maxFilterHertz, Internal::highPassWarned.outOfRange, "Teller::Audio: setHighPass()", " Hz"))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.highPassTransition, hertz);
  }

  void PlayingAudio::setHighPass(NoLimit)
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::highPassWarned, "setHighPass", "nothing is changed"))
    {
      playback->settings.highPassTransition.setNow(0.0);
    }
  }

  double PlayingAudio::getDelayTime() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::delayTimeWarned, "getDelayTime", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.delayTime;
  }

  Change PlayingAudio::setDelayTime(Milliseconds time)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::delayTimeWarned, "setDelayTime", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsRange(time.value(), Internal::minDelayMilliseconds, Internal::maxDelayMilliseconds, Internal::delayTimeWarned.outOfRange, "Teller::Audio: setDelayTime()", " ms"))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.delayTimeTransition, time.value());
  }

  double PlayingAudio::getDelayFeedback() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::delayFeedbackWarned, "getDelayFeedback", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.delayFeedback;
  }

  Change PlayingAudio::setDelayFeedback(double percent)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::delayFeedbackWarned, "setDelayFeedback", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsRange(percent, 0.0, 100.0, Internal::delayFeedbackWarned.outOfRange, "Teller::Audio: setDelayFeedback()", ""))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.delayFeedbackTransition, percent);
  }

  double PlayingAudio::getReverbSize() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::reverbSizeWarned, "getReverbSize", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.reverbSize;
  }

  Change PlayingAudio::setReverbSize(double percent)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::reverbSizeWarned, "setReverbSize", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsRange(percent, 0.0, 100.0, Internal::reverbSizeWarned.outOfRange, "Teller::Audio: setReverbSize()", ""))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.reverbSizeTransition, percent);
  }

  double PlayingAudio::getReverbMix() const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::reverbMixWarned, "getReverbMix", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.reverbMix;
  }

  Change PlayingAudio::setReverbMix(double percent)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id_, Internal::reverbMixWarned, "setReverbMix", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsRange(percent, 0.0, 100.0, Internal::reverbMixWarned.outOfRange, "Teller::Audio: setReverbMix()", ""))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.reverbMixTransition, percent);
  }
}
