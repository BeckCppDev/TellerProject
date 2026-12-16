#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Audio/SpeedChange.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/NoLimit.hpp>
#include <Teller/Units/Octaves.hpp>
#include <Teller/Units/Time.hpp>

#include <concepts>
#include <memory>

namespace Teller {
class Channel;

namespace Internal {
struct AudioState;
}

// 再生中の音1つ
class PlayingAudio {
public:
  void stop();
  void pause();
  void resume();

  void seek(Seconds time);

  [[nodiscard]] bool isPlaying() const;     // 無効な番号でも警告なし
  [[nodiscard]] double getPosition() const; // ファイル内の秒数

  [[nodiscard]] double getVolume() const;
  Change setVolume(double percent);
  // boolの誤渡し防止
  template <std::same_as<bool> T> Change setVolume(T) = delete;

  [[nodiscard]] bool isMuted() const;
  void setMute(bool muted);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setMute(T) = delete;

  [[nodiscard]] bool isLoop() const;
  void setLoop(bool loop);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setLoop(T) = delete;

  [[nodiscard]] double getSpeed() const;
  SpeedChange setSpeed(double percent);
  template <std::same_as<bool> T> SpeedChange setSpeed(T) = delete;

  [[nodiscard]] double getPitch() const;
  Change setPitch(double percent);
  Change setPitch(Octaves octaves);
  template <std::same_as<bool> T> Change setPitch(T) = delete;

  [[nodiscard]] double getPan() const;
  Change setPan(double position);
  template <std::same_as<bool> T> Change setPan(T) = delete;

  [[nodiscard]] double getLowPass() const;
  Change setLowPass(double hertz);
  void setLowPass(NoLimit);
  template <std::same_as<bool> T> Change setLowPass(T) = delete;

  [[nodiscard]] double getHighPass() const;
  Change setHighPass(double hertz);
  void setHighPass(NoLimit);
  template <std::same_as<bool> T> Change setHighPass(T) = delete;

  [[nodiscard]] double getDelayTime() const;
  Change setDelayTime(Seconds time);

  [[nodiscard]] double getDelayFeedback() const;
  Change setDelayFeedback(double percent);
  template <std::same_as<bool> T> Change setDelayFeedback(T) = delete;

  [[nodiscard]] double getReverbSize() const;
  Change setReverbSize(double percent);
  template <std::same_as<bool> T> Change setReverbSize(T) = delete;

  [[nodiscard]] double getReverbMix() const;
  Change setReverbMix(double percent);
  template <std::same_as<bool> T> Change setReverbMix(T) = delete;

private:
  friend class Audio;

  PlayingAudio(Internal::AudioState *state, int id) noexcept;

  Internal::AudioState *state_;
  int id_;
};

// 音声1つ(同時再生可)
// LoopCtrlが必要
class Audio {
public:
  // 相対パスの検索順: 実行ファイルの場所 -> ソースの場所
  Audio(Channel &channel, AssetPath path);

  virtual ~Audio();

  // 再生中の音はコピー対象外
  Audio(const Audio &other);
  Audio &operator=(const Audio &other);

  // 再生中の音も移動
  Audio(Audio &&other) noexcept;
  Audio &operator=(Audio &&other) noexcept;

  // 戻り値は再生番号(失敗時は-1)
  virtual int play();

  virtual void stop();
  virtual void pause();
  virtual void resume();

  // 現在位置からの秒数
  virtual void seek(Seconds time);

  // 一時停止中と残響中もtrue
  [[nodiscard]] virtual bool isPlaying() const;

  // 次のplay()の戻り値
  [[nodiscard]] virtual int getNextId() const;

  // セッターは再生中の音にも適用
  // ゲッターは次回再生分の値

  [[nodiscard]] virtual double getVolume() const;
  virtual Change setVolume(double percent); // 0〜100
  template <std::same_as<bool> T> Change setVolume(T) = delete;

  [[nodiscard]] virtual bool isMuted() const;
  virtual void setMute(bool muted);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setMute(T) = delete;

  [[nodiscard]] virtual bool isLoop() const;
  virtual void setLoop(bool loop); // falseなら現在の周回で終了
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setLoop(T) = delete;

  // 高さも変化(.keepPitch()で維持)
  [[nodiscard]] virtual double getSpeed() const;
  virtual SpeedChange setSpeed(double percent); // 1〜10000
  template <std::same_as<bool> T> SpeedChange setSpeed(T) = delete;

  // 200で1オクターブ上(速さは維持)
  [[nodiscard]] virtual double getPitch() const;
  virtual Change setPitch(double percent); // 1〜10000
  virtual Change setPitch(Octaves octaves);
  template <std::same_as<bool> T> Change setPitch(T) = delete;

  // エフェクト(チャンネルより先に適用)

  [[nodiscard]] virtual double getPan() const;
  virtual Change setPan(double position); // -100(左)〜100(右)
  template <std::same_as<bool> T> Change setPan(T) = delete;

  // 高音カット
  [[nodiscard]] virtual double getLowPass() const; // 無効なら0
  virtual Change setLowPass(double hertz);         // 20〜20000
  virtual void setLowPass(NoLimit);                // 無効化
  template <std::same_as<bool> T> Change setLowPass(T) = delete;

  // 低音カット
  [[nodiscard]] virtual double getHighPass() const; // 無効なら0
  virtual Change setHighPass(double hertz);         // 20〜20000
  virtual void setHighPass(NoLimit);                // 無効化
  template <std::same_as<bool> T> Change setHighPass(T) = delete;

  [[nodiscard]] virtual double getDelayTime() const; // 秒
  virtual Change setDelayTime(Seconds time);         // 0.001〜5秒

  // 反響の持続率(0なら無効・100なら減衰なし)
  [[nodiscard]] virtual double getDelayFeedback() const;
  virtual Change setDelayFeedback(double percent); // 0〜100
  template <std::same_as<bool> T> Change setDelayFeedback(T) = delete;

  [[nodiscard]] virtual double getReverbSize() const;
  virtual Change setReverbSize(double percent); // 0〜100
  template <std::same_as<bool> T> Change setReverbSize(T) = delete;

  // 残響の割合(0で無効)
  [[nodiscard]] virtual double getReverbMix() const;
  virtual Change setReverbMix(double percent); // 0〜100
  template <std::same_as<bool> T> Change setReverbMix(T) = delete;

  [[nodiscard]] virtual PlayingAudio operator[](int id);

private:
  std::unique_ptr<Internal::AudioState> state_;
};
} // namespace Teller
