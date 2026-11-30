#include <Audio/AudioBus.hpp>
#include <Audio/AudioState.hpp>

#include <Asset/AssetFiles.hpp>
#include <Loop/ClockInternal.hpp>

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

// 1周期分の音を作る流れ
// 1. 再生ごとに、ファイルと同じ周波数のミキサーとトラックで、周波数を変えずにデコードする
//    SDL3_mixerのトラックに周波数の変換を任せると、変換の先読みの分を読まずに出力するので
//    鳴らし始めの周期の末尾に無音が入り、ファイルの末尾の数フレームが失われる
//    ループの繰り返しもここで行う
// 2. 再生ごとのSDL_AudioStreamで48000Hzへ変換する
//    必要な量より多く入れてから取り出し、終端ではフラッシュする
// 3. 再生の音量を掛けてチャンネルごとに足し、チャンネルの音量を掛けて全体を足す
// 4. 出力機器へ送る
namespace Teller::Internal
{
  namespace
  {
    constexpr int outputFrequency = 48000;
    constexpr int outputChannels = 2;
    constexpr SDL_AudioSpec outputSpec{ SDL_AUDIO_F32, outputChannels, outputFrequency };

    // デコードもステレオで行うので、1フレームの大きさはどちらも同じ
    constexpr int frameBytes = static_cast<int>(sizeof(float)) * outputChannels;

    // 1回にデコードするフレーム数
    // 作る音はこの値に左右されない
    constexpr int decodeChunkFrames = 1024;

    // 出力機器のキューに保つ量を周期の数で表す
    // 少ないと途切れやすく、多いと遅延が増える
    constexpr double targetQueuedCycles = 2.0;

    // これより溜まったら、出力機器が止まっていたとみなして捨てる
    constexpr int maxQueuedCycles = 8;

    // クロックのずれを吸収する再生速度の調整の強さと上限
    constexpr double rateAdjustGain = 0.01;
    constexpr double maxRateAdjust = 0.005;

    struct Engine
    {
      bool libraryInitialized = false;

      SDL_AudioStream* device = nullptr;
      bool audioSubsystemInitialized = false;

      // 全てのチャンネルを足した、この周期の音
      std::vector<float> mixed;

      std::vector<float> scratch;

      // 48000÷fpsの余りを繰り越し、割り切れないfpsでも1秒を48000フレームにする
      int frameRemainder = 0;

      // キューの量の移動平均で、負ならまだ測っていない
      double averageQueuedBytes = -1.0;
    };

    // グローバルのAudioとChannelのデストラクタから呼ばれるので、破棄順に左右されないよう解放しない
    Engine& engine()
    {
      static auto* instance = new Engine;
      return *instance;
    }

    // 作った順に並ぶので、音を足す順番も毎回同じになる
    std::vector<AudioState*>& audios()
    {
      static auto* instance = new std::vector<AudioState*>;
      return *instance;
    }

    std::vector<ChannelState*>& channels()
    {
      static auto* instance = new std::vector<ChannelState*>;
      return *instance;
    }

    void logError(const char* what)
    {
      SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Teller::Audio: %s failed: %s", what, SDL_GetError());
    }

    // 失敗したときはログを出してfalseを返す
    bool initMixerLibrary()
    {
      Engine& state = engine();
      if (!state.libraryInitialized)
      {
        if (!MIX_Init())
        {
          logError("MIX_Init");
          return false;
        }
        state.libraryInitialized = true;
      }
      return true;
    }

    // 読み込みの失敗は、ファイルが違っても1回だけ警告する
    void warnLoadFailed([[maybe_unused]] const std::string& path)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Audio: play() failed to load %s: %s", path.c_str(), SDL_GetError());
      }
#endif
    }

    // SDL3_mixerのストリームと同じく、オーディオの終了処理で自動では破棄させない
    SDL_AudioStream* createStream(const SDL_AudioSpec& input, const SDL_AudioSpec& output)
    {
      SDL_AudioStream* stream = SDL_CreateAudioStream(&input, &output);
      if (stream != nullptr)
      {
        SDL_SetBooleanProperty(SDL_GetAudioStreamProperties(stream), SDL_PROP_AUDIOSTREAM_AUTO_CLEANUP_BOOLEAN, false);
      }
      return stream;
    }

    bool playTrack(MIX_Track* track, int loops, bool haltWhenExhausted)
    {
      const SDL_PropertiesID options = SDL_CreateProperties();
      SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, loops);
      SDL_SetBooleanProperty(options, MIX_PROP_PLAY_HALT_WHEN_EXHAUSTED_BOOLEAN, haltWhenExhausted);
      const bool played = MIX_PlayTrack(track, options);
      SDL_DestroyProperties(options);
      return played;
    }

    // 48000Hzで取り出せる量がneededBytes以上になるか、最後まで読み出すまでデコードする
    void fillResampler(PlaybackState& playback, int neededBytes, std::vector<float>& scratch)
    {
      const int chunkBytes = decodeChunkFrames * frameBytes;
      scratch.resize(static_cast<std::size_t>(chunkBytes / static_cast<int>(sizeof(float))));

      // 取り出せる量で判定するので、パディング分まで入れてから取り出すことになる
      while (!playback.sourceEnded && SDL_GetAudioStreamAvailable(playback.resampler) < neededBytes)
      {
        // このミキサーのトラックは1つなので、戻り値はデコードできた量になる
        const int generated = MIX_Generate(playback.decoder, scratch.data(), chunkBytes);
        if (generated > 0)
        {
          SDL_PutAudioStreamData(playback.resampler, scratch.data(), generated);
          playback.decodedFrames += generated / frameBytes;
        }
        if (generated >= chunkBytes)
        {
          continue;
        }

        // ループするなら、変換をフラッシュせずに先頭からのデコードを続けて入れるので、つなぎ目に無音が入らない
        // 1フレームも読めなかったときは無限に繰り返さないよう終える
        if (playback.loop && playback.decodedFrames > 0 && playTrack(playback.source, 0, true))
        {
          playback.decodedFrames = 0;
        }
        else
        {
          // パディングとして残っている分も取り出せるようにする
          playback.sourceEnded = true;
          SDL_FlushAudioStream(playback.resampler);
        }
      }
    }

    // その周期の分を48000Hzにしてplayback.cycleに入れる
    void decodeCycle(PlaybackState& playback, int frames, std::vector<float>& scratch)
    {
      const int neededBytes = frames * frameBytes;
      fillResampler(playback, neededBytes, scratch);

      playback.cycle.assign(static_cast<std::size_t>(frames) * outputChannels, 0.0f);
      SDL_GetAudioStreamData(playback.resampler, playback.cycle.data(), neededBytes);

      // 次の1フレームまでデコードしておき、長さが周期の整数倍の音でも、最後の周期を鳴らした時点で鳴り終わったと分かるようにする
      fillResampler(playback, frameBytes, scratch);
    }

    // 最後まで鳴らし終えたらtrue
    bool isDrained(const PlaybackState& playback)
    {
      return playback.sourceEnded && SDL_GetAudioStreamAvailable(playback.resampler) <= 0;
    }

    // fromに倍率を掛けてtoへ足す
    // 倍率は前の周期の終わりの倍率から1フレームずつ線形に変え、急な変化でプツッと鳴らないようにする
    void addWithGain(std::vector<float>& to, const std::vector<float>& from, double& appliedGain, double endGain, int frames)
    {
      const double startGain = appliedGain < 0.0 ? endGain : appliedGain;
      appliedGain = endGain;
      for (int frame = 0; frame < frames; ++frame)
      {
        const double gain = startGain + (endGain - startGain) * (frame + 1) / frames;
        for (int channel = 0; channel < outputChannels; ++channel)
        {
          const std::size_t at = static_cast<std::size_t>(frame) * outputChannels + channel;
          to[at] += static_cast<float>(from[at] * gain);
        }
      }
    }

    int nextCycleFrames(Engine& state)
    {
      const int fps = clockFps() > 0 ? clockFps() : 30;
      state.frameRemainder += outputFrequency;
      const int frames = state.frameRemainder / fps;
      state.frameRemainder %= fps;
      return frames;
    }

    void closeOutputDevice()
    {
      Engine& state = engine();
      if (state.device != nullptr)
      {
        SDL_DestroyAudioStream(state.device);
        state.device = nullptr;
      }
      if (state.audioSubsystemInitialized)
      {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        state.audioSubsystemInitialized = false;
      }
    }

    // 作った音には触れず、出力機器側の再生速度だけを調整するので、作る音は決定的なまま
    void sendToDevice(Engine& state, std::span<const float> samples)
    {
      if (state.device == nullptr || samples.empty())
      {
        return;
      }

      const int cycleBytes = static_cast<int>(samples.size_bytes());
      int queued = SDL_GetAudioStreamQueued(state.device);

      if (queued > cycleBytes * maxQueuedCycles)
      {
        SDL_ClearAudioStream(state.device);
        queued = 0;
      }

      // 空なら再生開始か処理落ちの後なので、1周期分の無音を先に入れてキューの余裕を作る
      // 作った音は欠けない
      if (queued == 0)
      {
        state.scratch.assign(samples.size(), 0.0f);
        SDL_PutAudioStreamData(state.device, state.scratch.data(), cycleBytes);
        state.averageQueuedBytes = -1.0;
      }

      SDL_PutAudioStreamData(state.device, samples.data(), cycleBytes);

      // キューの量が目安に近づくよう再生速度をわずかに変え、クロックのずれを吸収する
      const double queuedNow = SDL_GetAudioStreamQueued(state.device);
      state.averageQueuedBytes = state.averageQueuedBytes < 0.0 ? queuedNow : state.averageQueuedBytes * 0.95 + queuedNow * 0.05;
      const double target = cycleBytes * targetQueuedCycles;
      const double adjust = std::clamp((state.averageQueuedBytes - target) / target * rateAdjustGain, -maxRateAdjust, maxRateAdjust);
      SDL_SetAudioStreamFrequencyRatio(state.device, static_cast<float>(1.0 + adjust));
    }
  }

  SoundFile::SoundFile(std::filesystem::path writtenPath, std::filesystem::path sourceDirectory)
    : writtenPath(std::move(writtenPath))
    , sourceDirectory(std::move(sourceDirectory))
  {
  }

  SoundFile::~SoundFile()
  {
    if (audio != nullptr)
    {
      MIX_DestroyAudio(audio);
    }
  }

  MixSettings::MixSettings()
    : volumeTransition({
        .read = [this] { return volume; },
        .apply = [this](double value) { volume = value; },
        .canSmooth = [] { return true; },
      })
  {
  }

  void copyMixSettings(const MixSettings& from, MixSettings& to)
  {
    to.volume = from.volume;
    to.muted = from.muted;

    // follow()は値を写した後に呼ぶ
    to.volumeTransition.follow(from.volumeTransition);
  }

  double gainOf(const MixSettings& settings)
  {
    return settings.muted ? 0.0 : settings.volume / 100.0;
  }

  // グローバル変数の初期化から呼ばれるので、SDL3には触れない
  ChannelState::ChannelState(const Window& window)
    : window(&window)
  {
    channels().push_back(this);
  }

  ChannelState::~ChannelState()
  {
    std::erase(channels(), this);
  }

  PlaybackState::PlaybackState(std::shared_ptr<const SoundFile> file)
    : file(std::move(file))
  {
  }

  PlaybackState::~PlaybackState()
  {
    if (resampler != nullptr)
    {
      SDL_DestroyAudioStream(resampler);
    }
    if (decoder != nullptr)
    {
      // ミキサーと一緒にそのトラックも消える
      MIX_DestroyMixer(decoder);
    }
  }

  // グローバル変数の初期化から呼ばれるので、チャンネルの中身とファイルには触れない
  AudioState::AudioState(Channel& channel, std::shared_ptr<SoundFile> file)
    : channel(&channel)
    , file(std::move(file))
  {
    audios().push_back(this);
  }

  AudioState::~AudioState()
  {
    playbacks.clear();
    std::erase(audios(), this);
    if (audios().empty())
    {
      closeOutputDevice();
    }
  }

  bool loadSoundFile(SoundFile& file)
  {
    if (file.audio != nullptr)
    {
      return true;
    }
    if (file.loadAttempted)
    {
      return false;
    }
    file.loadAttempted = true;

    if (!initMixerLibrary())
    {
      return false;
    }

    // 長い曲でメモリを使いすぎないよう、ファイル全体を展開しない
    const std::string resolved = resolveAssetPath(file.writtenPath, file.sourceDirectory);
    file.audio = MIX_LoadAudio(nullptr, resolved.c_str(), false);
    if (file.audio == nullptr)
    {
      warnLoadFailed(resolved);
      return false;
    }

    SDL_AudioSpec spec;
    if (!MIX_GetAudioFormat(file.audio, &spec))
    {
      warnLoadFailed(resolved);
      MIX_DestroyAudio(file.audio);
      file.audio = nullptr;
      return false;
    }
    file.frequency = spec.freq;
    return true;
  }

  std::unique_ptr<PlaybackState> createPlayback(const std::shared_ptr<const SoundFile>& file)
  {
    auto playback = std::make_unique<PlaybackState>(file);
    const SDL_AudioSpec decodeSpec{ SDL_AUDIO_F32, outputChannels, file->frequency };

    playback->decoder = MIX_CreateMixer(&decodeSpec);
    if (playback->decoder == nullptr)
    {
      logError("MIX_CreateMixer");
      return nullptr;
    }
    playback->source = MIX_CreateTrack(playback->decoder);
    if (playback->source == nullptr || !MIX_SetTrackAudio(playback->source, file->audio))
    {
      logError("MIX_SetTrackAudio");
      return nullptr;
    }

    playback->resampler = createStream(decodeSpec, outputSpec);
    if (playback->resampler == nullptr)
    {
      logError("SDL_CreateAudioStream");
      return nullptr;
    }

    // 繰り返しはSDL3_mixerに任せず、fillResampler()で先頭へ戻す
    if (!playTrack(playback->source, 0, true))
    {
      logError("MIX_PlayTrack");
      return nullptr;
    }
    return playback;
  }

  void openOutputDevice()
  {
    Engine& state = engine();
    if (state.device != nullptr)
    {
      return;
    }

    if (!state.audioSubsystemInitialized)
    {
      if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
      {
        logError("SDL_InitSubSystem");
        return;
      }
      state.audioSubsystemInitialized = true;
    }

    state.device = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &outputSpec, nullptr, nullptr);
    if (state.device == nullptr)
    {
      logError("SDL_OpenAudioDeviceStream");
      return;
    }
    state.averageQueuedBytes = -1.0;

    // 開いた直後は一時停止している
    SDL_ResumeAudioStreamDevice(state.device);
  }

  std::span<const float> generateAudioCycle(int frames)
  {
    Engine& state = engine();
    const std::size_t samples = frames > 0 ? static_cast<std::size_t>(frames) * outputChannels : 0;
    state.mixed.assign(samples, 0.0f);
    if (frames <= 0)
    {
      return state.mixed;
    }

    for (ChannelState* channel : channels())
    {
      channel->mixed.assign(samples, 0.0f);
    }

    for (AudioState* audio : audios())
    {
      if (audio->playbacks.empty())
      {
        continue;
      }

      // チャンネルが消えた後は鳴らす先がないので止める
      const std::shared_ptr<ChannelState> channel = audio->channelState.lock();
      if (channel == nullptr)
      {
        audio->playbacks.clear();
        continue;
      }

      // 番号の小さい順に足すので、足す順番も毎回同じになる
      for (const auto& [id, playback] : audio->playbacks)
      {
        if (playback->paused)
        {
          continue;
        }
        decodeCycle(*playback, frames, state.scratch);
        addWithGain(channel->mixed, playback->cycle, playback->appliedGain, gainOf(playback->settings), frames);
      }

      // 最後まで鳴り終わった再生を消し、番号を空き番にする
      std::erase_if(audio->playbacks, [](const auto& entry)
      {
        return !entry.second->paused && isDrained(*entry.second);
      });
    }

    for (ChannelState* channel : channels())
    {
      addWithGain(state.mixed, channel->mixed, channel->appliedGain, gainOf(channel->settings), frames);
    }
    return state.mixed;
  }

  void deliverAudio()
  {
    Engine& state = engine();
    const std::span<const float> samples = generateAudioCycle(nextCycleFrames(state));
    sendToDevice(state, samples);
  }

  void stopWindowAudio(const Window* window)
  {
    for (AudioState* audio : audios())
    {
      const std::shared_ptr<ChannelState> channel = audio->channelState.lock();
      if (channel != nullptr && channel->window == window)
      {
        audio->playbacks.clear();
      }
    }
  }

  void disconnectChannels(const Window* window)
  {
    for (ChannelState* channel : channels())
    {
      if (channel->window == window)
      {
        channel->window = nullptr;
      }
    }
  }
}
