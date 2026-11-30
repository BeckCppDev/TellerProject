#include <Teller/Audio/Audio.hpp>
#include <Teller/Audio/Channel.hpp>

#include <Asset/AssetFiles.hpp>
#include <Audio/AudioState.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace Teller::Internal
{
  namespace
  {
    // 番号付きと番号なしの同じ名前の関数で共有し、理由ごとに1回だけ警告する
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

    Change noChange()
    {
      return Change(std::vector<Transition*>{}, 0.0);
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
      // 鳴っている音は、代入される側のものも止める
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
    state_->playbacks.clear();
  }

  void Audio::stop(int id)
  {
    const auto found = state_->playbacks.find(id);
    if (found == state_->playbacks.end())
    {
      Internal::warnInvalidId(Internal::stopWarned.invalidId, "stop", id, "nothing is changed");
      return;
    }
    state_->playbacks.erase(found);
  }

  void Audio::pause()
  {
    for (const auto& [id, playback] : state_->playbacks)
    {
      playback->paused = true;
    }
  }

  void Audio::pause(int id)
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id, Internal::pauseWarned, "pause", "nothing is changed"))
    {
      playback->paused = true;
    }
  }

  void Audio::resume()
  {
    for (const auto& [id, playback] : state_->playbacks)
    {
      playback->paused = false;
    }
  }

  void Audio::resume(int id)
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id, Internal::resumeWarned, "resume", "nothing is changed"))
    {
      playback->paused = false;
    }
  }

  bool Audio::isPlaying() const
  {
    return !state_->playbacks.empty();
  }

  bool Audio::isPlaying(int id) const
  {
    return state_->playbacks.contains(id);
  }

  int Audio::getNextId() const
  {
    return state_->nextId;
  }

  double Audio::getVolume() const
  {
    return state_->settings.volume;
  }

  double Audio::getVolume(int id) const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id, Internal::volumeWarned, "getVolume", "0 is returned");
    return playback == nullptr ? 0.0 : playback->settings.volume;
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

  // 番号を調べてから値を調べる
  Change Audio::setVolume(int id, double percent)
  {
    Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id, Internal::volumeWarned, "setVolume", "nothing is changed");
    if (playback == nullptr || !Internal::acceptsVolume(percent))
    {
      return Internal::noChange();
    }
    return Change(playback->settings.volumeTransition, percent);
  }

  bool Audio::isMuted() const
  {
    return state_->settings.muted;
  }

  bool Audio::isMuted(int id) const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id, Internal::muteWarned, "isMuted", "false is returned");
    return playback != nullptr && playback->settings.muted;
  }

  void Audio::setMute(bool muted)
  {
    state_->settings.muted = muted;
    for (const auto& [id, playback] : state_->playbacks)
    {
      playback->settings.muted = muted;
    }
  }

  void Audio::setMute(int id, bool muted)
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id, Internal::muteWarned, "setMute", "nothing is changed"))
    {
      playback->settings.muted = muted;
    }
  }

  bool Audio::isLoop() const
  {
    return state_->loop;
  }

  bool Audio::isLoop(int id) const
  {
    const Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id, Internal::loopWarned, "isLoop", "false is returned");
    return playback != nullptr && playback->loop;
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

  void Audio::setLoop(int id, bool loop)
  {
    if (Internal::PlaybackState* playback = Internal::findOrWarn(*state_, id, Internal::loopWarned, "setLoop", "nothing is changed"))
    {
      playback->loop = loop;
    }
  }
}
