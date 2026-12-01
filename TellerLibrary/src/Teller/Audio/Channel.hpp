#pragma once

#include <Teller/Audio/SpeedChange.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/NoLimit.hpp>
#include <Teller/Units/Octaves.hpp>
#include <Teller/Units/Time.hpp>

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

    // ここから下はエフェクト
    // このチャンネルで鳴らした音を足し合わせた後にかけるので、Audioのものの後にかかる

    // 左右の位置で、最初は0
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getPan() const;

    // -100で左だけ、0で中央、100で右だけから聞こえる
    // 反対側の音を小さくするだけで左右を混ぜ直さないので、-100では右の音が消える
    // -100〜100の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setPan(double position);

    // trueが1として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setPan(T) = delete;

    // 削り始める周波数(Hz)で、最初は外れていて0を返す
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getLowPass() const;

    // 渡した周波数より高い音を削る
    // 外れている状態から.smooth()を付けたときは、20000Hzから動き始める
    // 20〜20000の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setLowPass(double hertz);

    // 外す
    virtual void setLowPass(NoLimit);

    // trueが1Hzとして扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setLowPass(T) = delete;

    // 削り始める周波数(Hz)で、最初は外れていて0を返す
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getHighPass() const;

    // 渡した周波数より低い音を削る
    // 外れている状態から.smooth()を付けたときは、20Hzから動き始める
    // 20〜20000の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setHighPass(double hertz);

    // 外す
    virtual void setHighPass(NoLimit);

    // trueが1Hzとして扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setHighPass(T) = delete;

    // Delayの繰り返す間隔(ms)で、最初は300
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getDelayTime() const;

    // 単位のない数値はミリ秒として受け取り、1_secのように秒でも渡せる
    // 1〜5000msの外の値、NaN、無限大は警告を出して何もしない
    virtual Change setDelayTime(Milliseconds time);

    // Delayの繰り返す音の大きさ(%)で、最初は0
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getDelayFeedback() const;

    // 1回目の繰り返しを元の音のpercent%にし、その後も前の繰り返しのpercent%で繰り返す
    // 0にすると、残っている繰り返しが出切ってから外れ、100にすると小さくならずに続く
    // 0〜100の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setDelayFeedback(double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setDelayFeedback(T) = delete;

    // Reverbの部屋の広さ(%)で、最初は50
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getReverbSize() const;

    // 大きいほど長く響く
    // 0〜100の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setReverbSize(double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setReverbSize(T) = delete;

    // Reverbの響きの大きさ(%)で、最初は0
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getReverbMix() const;

    // 元の音と響きを混ぜる割合で、30なら元の音70%と響き30%、100なら響きだけになる
    // 0にすると外れる
    // 0〜100の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setReverbMix(double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setReverbMix(T) = delete;

  private:
    friend class Audio;

    // Audioにはweak_ptrで渡し、チャンネルの破棄を知らせる
    std::shared_ptr<Internal::ChannelState> state_;
  };
}
