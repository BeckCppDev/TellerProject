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

// trueならstop()、pause()、resume()、seek()で約10msかけて音を絞る・戻す
// Reverbの響きが消えて鳴り終わるときも、約10msかけて絞る
// falseならstop()、pause()、resume()はその場で切り替え、seek()は128フレームで絞る
// Reverbの響きは、消えたと判定した所で切る
// ライブラリのビルド時に決まるので、Modのコードで定義しても変わらない
#ifndef USE_TELLER_AUDIO_FADE
  #define USE_TELLER_AUDIO_FADE true
#endif

// ChannelとAudioの中身
// 音を作る処理はAudioEngine.cppにある
namespace Teller::Internal
{
  inline constexpr bool fadeEnabled = USE_TELLER_AUDIO_FADE;

  // stop()、pause()、resume()で音を絞る・戻すフレーム数(48000Hzで10ms)
  inline constexpr int fadeFrames = 480;

  // seek()で、飛ぶ前の音を絞るフレーム数と、飛んだ先の音を戻すフレーム数
  inline constexpr int seekFadeFrames = fadeEnabled ? fadeFrames : 128;

  // 音声ファイル1つ
  // コピーしたAudioと、そのAudioで鳴らしている再生が共有する
  struct SoundFile
  {
    SoundFile(std::filesystem::path writtenPath, std::filesystem::path sourceDirectory);

    // 音を読んでいる再生は、このファイルを共有しているので先に消えている
    ~SoundFile();

    SoundFile(const SoundFile&) = delete;
    SoundFile& operator=(const SoundFile&) = delete;

    // 利用者が書いたパスと、そのパスを書いたcppのフォルダ
    std::filesystem::path writtenPath;
    std::filesystem::path sourceDirectory;

    // 読み込むまではnullptr
    // ファイル全体を展開せず、鳴らす分だけデコードする
    MIX_Audio* audio = nullptr;

    // ファイルのサンプリング周波数
    int frequency = 0;

    // ファイルの長さ(ファイルの周波数のフレーム数)で、分からないときは負
    std::int64_t frames = -1;

    // 読み込みを試すのは1回だけ
    bool loadAttempted = false;
  };

  // チャンネルと再生の両方が持つ設定
  struct MixSettings
  {
    MixSettings();

    // Transitionがアドレスを登録するので、コピーと移動を禁止する
    MixSettings(const MixSettings&) = delete;
    MixSettings& operator=(const MixSettings&) = delete;

    // 0から100の%
    double volume = 100.0;

    // 本来の速さと高さに対する%
    double speed = 100.0;
    double pitch = 100.0;

    bool muted = false;

    // trueなら、速度を変えても高さを変えない
    bool keepPitch = false;

    // 左右の位置で、-100から100
    double pan = 0.0;

    // LowPassとHighPassの削り始める周波数(Hz)で、0なら外れている
    double lowPass = 0.0;
    double highPass = 0.0;

    // Delayの間隔(ms)と、繰り返す音の大きさ(%)
    double delayTime = 300.0;
    double delayFeedback = 0.0;

    // Reverbの部屋の広さと響きの大きさ(%)
    double reverbSize = 50.0;
    double reverbMix = 0.0;

    // 上の値を参照するので、値より後に並べる
    Transition volumeTransition;
    Transition speedTransition;
    Transition pitchTransition;
    Transition panTransition;

    // 外れているときは、受け付ける範囲のうち何も削らない側の端から.smooth()を始める
    Transition lowPassTransition;
    Transition highPassTransition;

    Transition delayTimeTransition;
    Transition delayFeedbackTransition;
    Transition reverbSizeTransition;
    Transition reverbMixTransition;
  };

  // fromが.smooth()で変わっている途中なら、toも同じ時刻に目標へ着く
  void copyMixSettings(const MixSettings& from, MixSettings& to);

  // 音に掛ける倍率で、ミュートなら0
  [[nodiscard]] double gainOf(const MixSettings& settings);

  // 速度と高さが受け付ける%の範囲
  // SDL3のSDL_SetAudioStreamFrequencyRatio()が受け付ける0.01倍から100倍に合わせる
  inline constexpr double minRatePercent = 1.0;
  inline constexpr double maxRatePercent = 10000.0;

  // 範囲の外の値、NaN、無限大はfalseを返し、warnedがfalseなら警告を出してtrueにする
  // whereは警告の文の先頭に入れるクラスと関数の名前
  [[nodiscard]] bool acceptsRate(double percent, bool& warned, const char* where);

  // 左右の位置が受け付ける範囲
  inline constexpr double minPan = -100.0;
  inline constexpr double maxPan = 100.0;

  // LowPassとHighPassが受け付ける周波数の範囲(Hz)
  inline constexpr double minFilterHertz = 20.0;
  inline constexpr double maxFilterHertz = 20000.0;

  // Delayの間隔が受け付ける範囲(ms)
  inline constexpr double minDelayMilliseconds = 1.0;
  inline constexpr double maxDelayMilliseconds = 5000.0;

  // minからmaxの外の値、NaN、無限大はfalseを返し、warnedがfalseなら警告を出してtrueにする
  // whereは警告の文の先頭に入れるクラスと関数の名前で、unitは警告の文で値の後に付ける単位
  [[nodiscard]] bool acceptsRange(double value, double min, double max, bool& warned, const char* where, const char* unit);

  struct ChannelState
  {
    explicit ChannelState(const Window& window);
    ~ChannelState();

    ChannelState(const ChannelState&) = delete;
    ChannelState& operator=(const ChannelState&) = delete;

    // つないだウインドウで、ウインドウが消えた後はnullptr
    const Window* window;

    MixSettings settings;

    // 前の周期の終わりに掛けた倍率
    // 次の周期はここから1フレームずつ変え、急な変化でプツッと鳴らないようにする
    // 負なら1周期も作っておらず、最初の周期は変化させない
    double appliedGain = -1.0;

    // この周期に、このチャンネルで鳴らした音を足したもの
    std::vector<float> mixed;

    EffectStage effects;
  };

  // play()で鳴らしたもの(再生)1つ
  // 1回分の音の読み出しと周波数の変換を、再生ごとに別々に持つので、同じ音を重ねて鳴らせる
  struct PlaybackState
  {
    explicit PlaybackState(std::shared_ptr<const SoundFile> file);
    ~PlaybackState();

    PlaybackState(const PlaybackState&) = delete;
    PlaybackState& operator=(const PlaybackState&) = delete;

    // 再生している間はファイルが消えないよう共有する
    std::shared_ptr<const SoundFile> file;

    // ファイルと同じ周波数のミキサーとトラックで、周波数を変えずにデコードする
    MIX_Mixer* decoder = nullptr;
    MIX_Track* source = nullptr;

    // デコードした音を48000Hzへ変換する
    // 速度もここで変える
    SDL_AudioStream* resampler = nullptr;

    // resamplerに設定した速度の倍率
    float resamplerRatio = 1.0f;

    // 速度を変えた後の音の高さを変える
    PitchStage pitchStage;

    EffectStage effects;

    // 鳴らし始めに、pitchStageの遅れの分の音を先に入れたらtrue
    bool primed = false;

    // pitchStageに入れた音のうち、まだ出していないフレーム数
    // 最後まで鳴らした後に入れる無音は数えない
    std::int64_t pendingFrames = 0;

    // 前の周期の終わりの、速度の倍率と高さの倍率と、.keepPitch()で速度による高さの変化を打ち消す倍率
    // 負なら1周期も作っていない
    double appliedSpeed = -1.0;
    double appliedPitch = -1.0;
    double appliedCompensation = -1.0;

    // この周期の分の、48000Hzに変換した音
    std::vector<float> cycle;

    // 今の1回分でデコードした、ファイルの周波数のフレーム数
    // 1フレームも読めない音を、ループで無限に繰り返さないために使う
    std::int64_t decodedFrames = 0;

    // 最後までデコードし、先頭に戻らなかったらtrue
    bool sourceEnded = false;

    bool paused = false;
    bool loop = false;

    // 今の再生位置で、ファイルの中の時間(秒)
    double position = 0.0;

    // seekPlayback()で動かした位置へ、次に音を作るときに飛ぶならtrue
    bool seekPending = false;

    // 前の周期に音を作ったか
    // 一時停止していたときは、位置を飛ばす前の音を絞らなくてよい
    bool renderedLastCycle = false;

    // seek()でエフェクトの前に掛ける倍率の分子で、分母はseekFadeFrames
    // 整数で数えるので、周期の分け方によらず同じ長さで絞る
    int seekLevel = seekFadeFrames;

    // pause()、resume()、stop()でエフェクトの後に掛ける倍率の分子で、分母はfadeFrames
    // DelayとReverbの響きも一緒に絞る
    int outputLevel = fadeFrames;

    // pause()の後に絞るために読み進めたらtrue
    // resume()のときに止めた位置から読み直す
    bool renderedWhilePaused = false;

    MixSettings settings;

    // ChannelState::appliedGainと同じ
    double appliedGain = -1.0;
  };

  struct AudioState
  {
    AudioState(Channel& channel, std::shared_ptr<SoundFile> file);

    // 鳴っている音を全て止める
    // 最後のAudioが消えたら出力機器を閉じる
    ~AudioState();

    AudioState(const AudioState&) = delete;
    AudioState& operator=(const AudioState&) = delete;

    // 別のcppのグローバル変数のチャンネルはまだ作られていないことがあるので、中身は最初のplay()まで読まない
    Channel* channel;
    bool channelResolved = false;
    std::weak_ptr<ChannelState> channelState;

    std::shared_ptr<SoundFile> file;

    // これから鳴らすものの設定
    MixSettings settings;
    bool loop = false;

    // キーはplay()が返した番号
    std::map<int, std::unique_ptr<PlaybackState>> playbacks;

    int nextId = 0;
  };

  // 読み込み済みならtrueを返す
  // 失敗したときは警告を出してfalseを返し、次からは読み直さずにfalseを返す
  bool loadSoundFile(SoundFile& file);

  // 最初から鳴らし始めた再生を作る
  // 失敗したときはログを出してnullptrを返す
  [[nodiscard]] std::unique_ptr<PlaybackState> createPlayback(const std::shared_ptr<const SoundFile>& file);

  // 再生位置をseconds秒動かす
  // 先頭より前は、ループしない音は0、ループする音は末尾の側へ回り込む
  // 末尾を越えたら、ループしない音は最後まで鳴ったときと同じ扱いになり、ループする音は先頭の側へ回り込む
  // 実際に飛ぶのは次に音を作るときで、positionはすぐに変わる
  void seekPlayback(PlaybackState& playback, double seconds);

  // 止めた再生を、絞り終えるまで鳴らしてから消す
  // 絞らない設定のとき、もう聞こえていないとき、チャンネルが消えた後はその場で消す
  void stopPlayback(std::unique_ptr<PlaybackState> playback, const std::weak_ptr<ChannelState>& channel);

  // pause()した再生を、止めた位置の続きから鳴らす
  void resumePlayback(PlaybackState& playback);

  // 出力機器をまだ開いていなければ開く
  // 開けなくても音は作り続けるので、play()は失敗にしない
  void openOutputDevice();
}
