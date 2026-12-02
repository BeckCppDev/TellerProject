#include <Audio/AudioBus.hpp>
#include <Audio/AudioState.hpp>

#include <Asset/AssetFiles.hpp>
#include <Loop/ClockInternal.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>

// 1周期分の音を作る流れ
// 1. 再生ごとに、ファイルと同じ周波数のミキサーとトラックで、周波数を変えずにデコードする
//    SDL3_mixerのトラックに周波数の変換を任せると、変換の先読みの分を読まずに出力するので
//    鳴らし始めの周期の末尾に無音が入り、ファイルの末尾の数フレームが失われる
//    ループの繰り返しもここで行う
// 2. 再生ごとのSDL_AudioStreamで48000Hzへ変換し、速度も変える
//    必要な量より多く入れてから取り出し、終端ではフラッシュする
// 3. 再生ごとのPitchStageで高さを変える
//    PitchStageは遅れて出すので、鳴らし始めと位置を飛ばした直後にその分を先に入れ、出す音を再生の位置に合わせる
//    .keepPitch()で速度による高さの変化を打ち消す倍率は、2.で速度を変えた音と一緒に渡す
// 4. 再生ごとのEffectStageで、その再生のエフェクトをかける
// 5. 再生の音量を掛けてチャンネルごとに足す
//    音量とミュートはエフェクトの後に掛けるので、ミュートすればエフェクトの響きも消える
// 6. チャンネルごとのEffectStageで、チャンネルのエフェクトをかける
// 7. チャンネルの音量を掛けて全体を足し、出力機器へ送る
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

    // 速度と高さの倍率を変える間隔
    // 周期の途中でも少しずつ変え、.smooth()で変えている音が段になって聞こえないようにする
    constexpr int controlFrames = 256;

    // 出力機器のキューに保つ量を周期の数で表す
    // 少ないと途切れやすく、多いと遅延が増える
    constexpr double targetQueuedCycles = 2.0;

    // これより溜まったら、出力機器が止まっていたとみなして捨てる
    constexpr int maxQueuedCycles = 8;

    // クロックのずれを吸収する再生速度の調整の強さと上限
    constexpr double rateAdjustGain = 0.01;
    constexpr double maxRateAdjust = 0.005;

    // stop()の後、絞り終えるまで鳴らす再生と、足す先のチャンネル
    struct StoppingPlayback
    {
      std::unique_ptr<PlaybackState> playback;
      std::weak_ptr<ChannelState> channel;
    };

    struct Engine
    {
      bool libraryInitialized = false;

      SDL_AudioStream* device = nullptr;
      bool audioSubsystemInitialized = false;

      // 全てのチャンネルを足した、この周期の音
      std::vector<float> mixed;

      std::vector<float> scratch;

      // 48000Hzに変換した、PitchStageに入れる前の音
      std::vector<float> converted;

      // 鳴らし始めに先に入れた分の、捨てる音
      std::vector<float> discarded;

      // 48000÷fpsの余りを繰り越し、割り切れないfpsでも1秒を48000フレームにする
      int frameRemainder = 0;

      // キューの量の移動平均で、負ならまだ測っていない
      double averageQueuedBytes = -1.0;

      // stop()した順に並ぶので、音を足す順番も毎回同じになる
      std::vector<StoppingPlayback> stopping;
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

    // startFrameはファイルの周波数のフレーム数で、そこから鳴らす
    bool playTrack(MIX_Track* track, int loops, bool haltWhenExhausted, std::int64_t startFrame = 0)
    {
      const SDL_PropertiesID options = SDL_CreateProperties();
      SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, loops);
      SDL_SetBooleanProperty(options, MIX_PROP_PLAY_HALT_WHEN_EXHAUSTED_BOOLEAN, haltWhenExhausted);
      SDL_SetNumberProperty(options, MIX_PROP_PLAY_START_FRAME_NUMBER, startFrame);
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

    // 速度の倍率を、ChannelとAudioの速度の掛け算で求める
    double speedRatioOf(const MixSettings& playback, const MixSettings& channel)
    {
      constexpr double minRatio = minRatePercent / 100.0;
      constexpr double maxRatio = maxRatePercent / 100.0;
      return std::clamp(playback.speed / 100.0 * (channel.speed / 100.0), minRatio, maxRatio);
    }

    // setPitch()による高さの倍率を、ChannelとAudioの高さの掛け算で求める
    double pitchOf(const MixSettings& playback, const MixSettings& channel)
    {
      return playback.pitch / 100.0 * (channel.pitch / 100.0);
    }

    // .keepPitch()を付けた側の、速度で変わる高さを打ち消す倍率
    // 高さの倍率と分けてPitchStageに渡し、PitchStageが掛けて範囲に収める
    double compensationOf(const MixSettings& playback, const MixSettings& channel)
    {
      double compensation = 1.0;
      if (playback.keepPitch)
      {
        compensation /= playback.speed / 100.0;
      }
      if (channel.keepPitch)
      {
        compensation /= channel.speed / 100.0;
      }
      return compensation;
    }

    void applySpeed(PlaybackState& playback, double ratio)
    {
      // 端の倍率どうしの間を補ったときの丸めの誤差で、SDL3が受け付けない値にならないようにする
      constexpr float minRatio = static_cast<float>(minRatePercent / 100.0);
      constexpr float maxRatio = static_cast<float>(maxRatePercent / 100.0);
      const float value = std::clamp(static_cast<float>(ratio), minRatio, maxRatio);
      if (value != playback.resamplerRatio)
      {
        SDL_SetAudioStreamFrequencyRatio(playback.resampler, value);
        playback.resamplerRatio = value;
      }
    }

    // 48000Hzに変換した音をframesフレーム取り出してtoに入れる
    // 最後まで鳴らし終えて足りない分は0にする
    void pullConverted(PlaybackState& playback, int frames, std::vector<float>& to, std::vector<float>& scratch)
    {
      const int neededBytes = frames * frameBytes;
      fillResampler(playback, neededBytes, scratch);
      to.assign(static_cast<std::size_t>(frames) * outputChannels, 0.0f);
      const int gotBytes = SDL_GetAudioStreamData(playback.resampler, to.data(), neededBytes);
      if (gotBytes > 0)
      {
        playback.pendingFrames += gotBytes / frameBytes;
      }
    }

    // ファイルの長さ(秒)で、分からないときは負
    double durationOf(const PlaybackState& playback)
    {
      const SoundFile& file = *playback.file;
      return file.frames < 0 ? -1.0 : static_cast<double>(file.frames) / file.frequency;
    }

    // 48000Hzでframesフレーム鳴らした分だけ、再生位置をファイルの中の時間で進める
    void advancePosition(PlaybackState& playback, int frames)
    {
      playback.position += frames * static_cast<double>(playback.resamplerRatio) / outputFrequency;
      const double duration = durationOf(playback);
      if (duration <= 0.0)
      {
        return;
      }
      if (playback.loop)
      {
        playback.position = std::fmod(playback.position, duration);
      }
      else
      {
        playback.position = (std::min)(playback.position, duration);
      }
    }

    struct Rates
    {
      double speedStart;
      double speedEnd;
      double pitchStart;
      double pitchEnd;

      // .keepPitch()で速度による高さの変化を打ち消す倍率
      double compensationStart;
      double compensationEnd;

      // progressは周期の中の割合
      [[nodiscard]] double speedAt(double progress) const
      {
        return speedStart + (speedEnd - speedStart) * progress;
      }

      [[nodiscard]] double pitchAt(double progress) const
      {
        return pitchStart + (pitchEnd - pitchStart) * progress;
      }

      [[nodiscard]] double compensationAt(double progress) const
      {
        return compensationStart + (compensationEnd - compensationStart) * progress;
      }
    };

    // PitchStageの遅れの分を先に入れ、出てきた分を捨てる
    // PitchStageは常に1フレーム分先を読んでいるので、最後まで読んだことは最後の音を出す前に分かる
    void prime(PlaybackState& playback, double speed, double pitch, double compensation, Engine& state)
    {
      playback.primed = true;
      applySpeed(playback, speed);
      pullConverted(playback, PitchStage::delayFrames, state.converted, state.scratch);
      state.discarded.resize(state.converted.size());
      playback.pitchStage.process(state.converted.data(), state.discarded.data(), PitchStage::delayFrames, pitch, compensation);
    }

    // playback.cycleのfromフレーム目からtoフレーム目の手前までを作る
    // framesは周期のフレーム数で、速度と高さの倍率を周期の中の割合で決めるのに使う
    // advanceがfalseなら再生位置を進めない
    void renderRange(PlaybackState& playback, int from, int to, int frames, const Rates& rates, bool advance, Engine& state)
    {
      for (int done = from; done < to;)
      {
        const int count = (std::min)(controlFrames, to - done);
        const double progress = static_cast<double>(done + count) / frames;
        applySpeed(playback, rates.speedAt(progress));
        pullConverted(playback, count, state.converted, state.scratch);
        float* out = playback.cycle.data() + static_cast<std::size_t>(done) * outputChannels;
        playback.pitchStage.process(state.converted.data(), out, count, rates.pitchAt(progress), rates.compensationAt(progress));

        // 最後まで鳴らした後に入れた無音は数えていないので、出した分を引いて0より下にしない
        playback.pendingFrames = (std::max)(std::int64_t{ 0 }, playback.pendingFrames - count);
        if (advance)
        {
          advancePosition(playback, count);
        }
        done += count;
      }
    }

    // seekPlayback()で動かした位置から読み直す
    void applySeek(PlaybackState& playback)
    {
      playback.seekPending = false;
      SDL_ClearAudioStream(playback.resampler);
      playback.pitchStage.reset();
      playback.primed = false;
      playback.pendingFrames = 0;

      const SoundFile& file = *playback.file;
      const double duration = durationOf(playback);
      if (!playback.loop && duration >= 0.0 && playback.position >= duration)
      {
        playback.sourceEnded = true;
        return;
      }

      // 秒をフレームに直したときの小数の誤差で1フレームずれないよう、四捨五入する
      std::int64_t startFrame = std::llround(playback.position * file.frequency);
      if (file.frames > 0)
      {
        startFrame = (std::min)(startFrame, file.frames - 1);
      }
      if (!playTrack(playback.source, 0, true, startFrame))
      {
        logError("MIX_PlayTrack");
        playback.sourceEnded = true;
        return;
      }
      playback.sourceEnded = false;

      // 1フレームも読めない音と取り違えないよう、飛ばした所までは読んだものとして数える
      playback.decodedFrames = startFrame;
    }

    // samplesのfromフレームからtoの手前まで、1フレームごとにlevelをtargetへ1近づけ、level÷lengthを掛ける
    void applyRamp(std::vector<float>& samples, int from, int to, int& level, int target, int length)
    {
      for (int frame = from; frame < to; ++frame)
      {
        if (level < target)
        {
          ++level;
        }
        else if (level > target)
        {
          --level;
        }
        const double gain = static_cast<double>(level) / length;
        for (int channel = 0; channel < outputChannels; ++channel)
        {
          float& sample = samples[static_cast<std::size_t>(frame) * outputChannels + channel];
          sample = static_cast<float>(sample * gain);
        }
      }
    }

    // その周期の分を作ってplayback.cycleに入れる
    // 速度と高さの倍率は、前の周期の終わりの値から、この周期の終わりの値へ少しずつ変える
    // advanceがfalseなら再生位置を進めない
    void renderCycle(PlaybackState& playback, int frames, double speedEnd, double pitchEnd, double compensationEnd, bool advance, Engine& state)
    {
      const Rates rates
      {
        .speedStart = playback.appliedSpeed < 0.0 ? speedEnd : playback.appliedSpeed,
        .speedEnd = speedEnd,
        .pitchStart = playback.appliedPitch < 0.0 ? pitchEnd : playback.appliedPitch,
        .pitchEnd = pitchEnd,
        .compensationStart = playback.appliedCompensation < 0.0 ? compensationEnd : playback.appliedCompensation,
        .compensationEnd = compensationEnd,
      };
      playback.appliedSpeed = speedEnd;
      playback.appliedPitch = pitchEnd;
      playback.appliedCompensation = compensationEnd;
      playback.cycle.resize(static_cast<std::size_t>(frames) * outputChannels);

      // 一時停止で絞り切った音は飛ぶ前に絞らず、飛んだ先の音はoutputLevelで戻す
      const bool silentBefore = playback.outputLevel == 0;

      int done = 0;
      if (playback.seekPending)
      {
        // 前の周期から続けて鳴らしている音は、周期をまたいでも絞り切ってから飛ぶ
        const bool fadeOut = playback.renderedLastCycle && playback.primed && !silentBefore;
        if (fadeOut)
        {
          done = (std::min)(playback.seekLevel, frames);
          renderRange(playback, 0, done, frames, rates, false, state);
          applyRamp(playback.cycle, 0, done, playback.seekLevel, 0, seekFadeFrames);
        }

        if (!fadeOut || playback.seekLevel == 0)
        {
          applySeek(playback);
          if constexpr (fadeEnabled)
          {
            // 鳴らし始めの周期に飛んだときも戻す
            playback.seekLevel = silentBefore ? seekFadeFrames : 0;
          }
          else
          {
            playback.seekLevel = fadeOut ? 0 : seekFadeFrames;
          }
        }
        else
        {
          // この周期は全て飛ぶ前の音で埋めた
          return;
        }
      }

      if (!playback.primed)
      {
        const double progress = static_cast<double>(done) / frames;
        prime(playback, rates.speedAt(progress), rates.pitchAt(progress), rates.compensationAt(progress), state);
      }
      renderRange(playback, done, frames, frames, rates, advance, state);

      // 飛んだ先の音を戻す
      if (playback.seekLevel < seekFadeFrames)
      {
        applyRamp(playback.cycle, done, frames, playback.seekLevel, seekFadeFrames, seekFadeFrames);
      }
    }

    // 最後まで鳴らし終えたらtrue
    bool isDrained(const PlaybackState& playback)
    {
      return playback.sourceEnded && playback.pendingFrames == 0 && SDL_GetAudioStreamAvailable(playback.resampler) <= 0;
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

    // 再生1つのその周期の分を作り、エフェクトと音量を掛けてチャンネルの音に足す
    // stoppingはstop()の後に絞っている再生ならtrue
    void mixPlayback(PlaybackState& playback, ChannelState& channel, int frames, bool stopping, Engine& state)
    {
      // 絞っている間は再生位置を進めない
      const bool fadingOut = stopping || playback.paused;
      renderCycle(playback, frames, speedRatioOf(playback.settings, channel.settings), pitchOf(playback.settings, channel.settings), compensationOf(playback.settings, channel.settings), !fadingOut, state);
      playback.renderedLastCycle = true;
      if (playback.paused)
      {
        playback.renderedWhilePaused = true;
      }
      playback.effects.process(playback.cycle.data(), frames, playback.settings);

      if constexpr (fadeEnabled)
      {
        // 倍率が1のままなら掛けない
        const int target = fadingOut ? 0 : fadeFrames;
        if (playback.outputLevel != fadeFrames || target != fadeFrames)
        {
          applyRamp(playback.cycle, 0, frames, playback.outputLevel, target, fadeFrames);
        }
      }
      addWithGain(channel.mixed, playback.cycle, playback.appliedGain, gainOf(playback.settings), frames);
    }

    // stop()の後の再生を鳴らし、絞り終えたものを消す
    void mixStopping(int frames, Engine& state)
    {
      for (StoppingPlayback& stopping : state.stopping)
      {
        const std::shared_ptr<ChannelState> channel = stopping.channel.lock();
        if (channel != nullptr)
        {
          mixPlayback(*stopping.playback, *channel, frames, true, state);
        }
        if (channel == nullptr || stopping.playback->outputLevel == 0)
        {
          stopping.playback.reset();
        }
      }
      std::erase_if(state.stopping, [](const StoppingPlayback& stopping)
      {
        return stopping.playback == nullptr;
      });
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
    , speedTransition({
        .read = [this] { return speed; },
        .apply = [this](double value) { speed = value; },
        .canSmooth = [] { return true; },
      })
    , pitchTransition({
        .read = [this] { return pitch; },
        .apply = [this](double value) { pitch = value; },
        .canSmooth = [] { return true; },
      })
    , panTransition({
        .read = [this] { return pan; },
        .apply = [this](double value) { pan = value; },
        .canSmooth = [] { return true; },
      })
    , lowPassTransition({
        .read = [this] { return lowPass > 0.0 ? lowPass : maxFilterHertz; },
        .apply = [this](double value) { lowPass = value; },
        .canSmooth = [] { return true; },
      })
    , highPassTransition({
        .read = [this] { return highPass > 0.0 ? highPass : minFilterHertz; },
        .apply = [this](double value) { highPass = value; },
        .canSmooth = [] { return true; },
      })
    , delayTimeTransition({
        .read = [this] { return delayTime; },
        .apply = [this](double value) { delayTime = value; },
        .canSmooth = [] { return true; },
      })
    , delayFeedbackTransition({
        .read = [this] { return delayFeedback; },
        .apply = [this](double value) { delayFeedback = value; },
        .canSmooth = [] { return true; },
      })
    , reverbSizeTransition({
        .read = [this] { return reverbSize; },
        .apply = [this](double value) { reverbSize = value; },
        .canSmooth = [] { return true; },
      })
    , reverbMixTransition({
        .read = [this] { return reverbMix; },
        .apply = [this](double value) { reverbMix = value; },
        .canSmooth = [] { return true; },
      })
  {
  }

  void copyMixSettings(const MixSettings& from, MixSettings& to)
  {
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

    // follow()は値を写した後に呼ぶ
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

  double gainOf(const MixSettings& settings)
  {
    return settings.muted ? 0.0 : settings.volume / 100.0;
  }

  bool acceptsRate(double percent, bool& warned, [[maybe_unused]] const char* where)
  {
    // NaNも弾くよう、範囲内かどうかを否定する形で比べる
    if (percent >= minRatePercent && percent <= maxRatePercent)
    {
      return true;
    }
#ifndef NDEBUG
    if (!warned)
    {
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s needs a value from 1 to 10000 percent, but %g percent was given, so nothing is changed", where, percent);
    }
#endif
    warned = true;
    return false;
  }

  bool acceptsRange(double value, double min, double max, bool& warned, [[maybe_unused]] const char* where, [[maybe_unused]] const char* unit)
  {
    // NaNも弾くよう、範囲内かどうかを否定する形で比べる
    if (value >= min && value <= max)
    {
      return true;
    }
#ifndef NDEBUG
    if (!warned)
    {
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s needs a value from %g to %g%s, but %g%s was given, so nothing is changed", where, min, max, unit, value, unit);
    }
#endif
    warned = true;
    return false;
  }

  // グローバル変数の初期化から呼ばれるので、SDL3には触れない
  ChannelState::ChannelState(const Window& window)
    : window(&window)
    , effects(outputFrequency)
  {
    channels().push_back(this);
  }

  ChannelState::~ChannelState()
  {
    std::erase(channels(), this);
  }

  PlaybackState::PlaybackState(std::shared_ptr<const SoundFile> file)
    : file(std::move(file))
    , effects(outputFrequency)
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
    std::erase(audios(), this);
    if (audios().empty())
    {
      // 絞っている途中の音も消してから出力機器を閉じる
      playbacks.clear();
      engine().stopping.clear();
      closeOutputDevice();
      return;
    }

    // stop()と同じく絞って止める
    for (auto& [id, playback] : playbacks)
    {
      stopPlayback(std::move(playback), channelState);
    }
    playbacks.clear();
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

    const Sint64 duration = MIX_GetAudioDuration(file.audio);
    file.frames = duration >= 0 ? duration : -1;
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

  void seekPlayback(PlaybackState& playback, double seconds)
  {
    const double duration = durationOf(playback);
    double target = playback.position + seconds;
    if (playback.loop && duration > 0.0)
    {
      target = std::fmod(target, duration);
      if (target < 0.0)
      {
        target += duration;
      }

      // 足したときの丸めでちょうど末尾になったら、先頭にする
      if (target >= duration)
      {
        target = 0.0;
      }
    }
    else
    {
      target = (std::max)(target, 0.0);
      if (duration >= 0.0)
      {
        target = (std::min)(target, duration);
      }
    }
    playback.position = target;
    playback.seekPending = true;
  }

  void stopPlayback(std::unique_ptr<PlaybackState> playback, const std::weak_ptr<ChannelState>& channel)
  {
    // 1周期も作っていない再生と、一時停止で絞り切った再生は、もう聞こえていない
    const bool audible = playback->renderedLastCycle && playback->outputLevel > 0;
    if (fadeEnabled && audible && !channel.expired())
    {
      engine().stopping.push_back({ std::move(playback), channel });
    }
  }

  void resumePlayback(PlaybackState& playback)
  {
    if (!playback.paused)
    {
      return;
    }
    playback.paused = false;

    // 絞るために読み進めた分を戻すため、止めた位置へ飛ぶ
    if (playback.renderedWhilePaused)
    {
      playback.seekPending = true;
      playback.renderedWhilePaused = false;
    }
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
        // 一時停止した音は絞り終えてから作るのをやめる
        if (playback->paused && (!fadeEnabled || playback->outputLevel == 0))
        {
          playback->renderedLastCycle = false;
          continue;
        }
        mixPlayback(*playback, *channel, frames, false, state);
      }

      // 最後まで鳴り終わり、DelayとReverbの響きも消えた再生を消し、番号を空き番にする
      // 飛ぶ前の音を絞っている再生は、飛んだ先の音がまだあるので消さない
      std::erase_if(audio->playbacks, [](const auto& entry)
      {
        const PlaybackState& playback = *entry.second;
        return !playback.paused && !playback.seekPending && isDrained(playback) && !playback.effects.hasTail();
      });
    }

    mixStopping(frames, state);

    // 何も鳴っていないチャンネルにもかけ、前の周期までの音の続きを出す
    for (ChannelState* channel : channels())
    {
      channel->effects.process(channel->mixed.data(), frames, channel->settings);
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
        for (auto& [id, playback] : audio->playbacks)
        {
          stopPlayback(std::move(playback), channel);
        }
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
