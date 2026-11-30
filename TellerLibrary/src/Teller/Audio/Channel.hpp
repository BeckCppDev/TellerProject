#pragma once

#include <Teller/Smooth/Change.hpp>

#include <concepts>
#include <memory>

namespace Teller
{
  class Audio;
  class Window;

  namespace Internal
  {
    struct ChannelState;
  }

  // 音をまとめて操作するチャンネル1つ
  // Audioはチャンネルにつないで鳴らす
  // 聞こえる音量は、チャンネルの音量と、鳴らしたもの(再生)ごとの音量の掛け算になる
  // つないだWindowが閉じたとき、バツを押したときの設定がCloseBehavior::quitなら、このチャンネルで鳴っている音は止まる
  class Channel
  {
  public:
    // windowの参照を保存するだけなので、windowはopen()の前でもよい
    explicit Channel(const Window& window);
    virtual ~Channel();

    // つないだAudioが参照するので、コピーと移動を禁止する
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;

    // 0から100の%で、最初は100
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getVolume() const;

    // このチャンネルで鳴らす全ての音に掛ける
    // 0〜100の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setVolume(double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setVolume(T) = delete;

    // 最初はfalse
    [[nodiscard]] virtual bool isMuted() const;

    // 音量の設定は変えずに無音にする
    virtual void setMute(bool muted);

  private:
    friend class Audio;

    // Audioにはweak_ptrで渡し、チャンネルの破棄を知らせる
    std::shared_ptr<Internal::ChannelState> state_;
  };
}
