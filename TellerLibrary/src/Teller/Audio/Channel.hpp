#pragma once

#include <Teller/Audio/SpeedChange.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Octaves.hpp>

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
    // 番号などの数がtrueやfalseとして扱われないよう、bool以外を渡すとコンパイルエラーにする
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setMute(T) = delete;

    // 本来の速さに対する%で、最初は100
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getSpeed() const;

    // このチャンネルで鳴らす全ての音の速さに掛ける
    // 何も付けなければ高さも一緒に変わり、.keepPitch()を付けると高さを保つ
    // .keepPitch()を付けたかどうかは、Audioの側とは別に効く
    // 1〜10000の外の値、NaN、無限大は警告を出して何もしない
    virtual SpeedChange setSpeed(double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    SpeedChange setSpeed(T) = delete;

    // 本来の高さに対する%で、最初は100
    // オクターブで渡したときも%で返す
    [[nodiscard]] virtual double getPitch() const;

    // このチャンネルで鳴らす全ての音の高さに掛ける
    // 200で1オクターブ上、50で1オクターブ下になり、1_octのようにオクターブでも渡せる
    // %にして1〜10000の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setPitch(double percent);
    virtual Change setPitch(Octaves octaves);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setPitch(T) = delete;

  private:
    friend class Audio;

    // Audioにはweak_ptrで渡し、チャンネルの破棄を知らせる
    std::shared_ptr<Internal::ChannelState> state_;
  };
}
