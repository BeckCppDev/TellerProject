#pragma once

#include <Teller/Audio/SpeedChange.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/NoLimit.hpp>
#include <Teller/Units/Octaves.hpp>
#include <Teller/Units/Time.hpp>

#include <concepts>
#include <memory>

namespace Teller {
class Audio;
class Window;

namespace Internal {
struct ChannelState;
}

// Audioの出力先
// Window::isQuitOnClose()がtrueなら閉じると全停止
class Channel {
public:
  // open()前でも可
  explicit Channel(const Window &window);
  virtual ~Channel();

  Channel(const Channel &) = delete;
  Channel &operator=(const Channel &) = delete;

  // 音量・速さ・高さはAudioの値と乗算
  [[nodiscard]] virtual double getVolume() const;
  virtual Change setVolume(double percent); // 0〜100
  // boolの誤渡し防止
  template <std::same_as<bool> T> Change setVolume(T) = delete;

  [[nodiscard]] virtual bool isMuted() const;
  virtual void setMute(bool muted);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setMute(T) = delete;

  // 高さも変化(.keepPitch()で維持)
  [[nodiscard]] virtual double getSpeed() const;
  virtual SpeedChange setSpeed(double percent); // 1〜10000
  template <std::same_as<bool> T> SpeedChange setSpeed(T) = delete;

  // 200で1オクターブ上(速さは維持)
  [[nodiscard]] virtual double getPitch() const;
  virtual Change setPitch(double percent); // 1〜10000
  virtual Change setPitch(Octaves octaves);
  template <std::same_as<bool> T> Change setPitch(T) = delete;

  // エフェクト(Audioより後に適用)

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

private:
  friend class Audio;

  // Audioはweak_ptrで参照
  std::shared_ptr<Internal::ChannelState> state_;
};
} // namespace Teller
