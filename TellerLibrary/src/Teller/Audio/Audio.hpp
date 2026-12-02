#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Audio/SpeedChange.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/NoLimit.hpp>
#include <Teller/Units/Octaves.hpp>
#include <Teller/Units/Time.hpp>

#include <concepts>
#include <memory>

namespace Teller
{
  class Channel;

  namespace Internal
  {
    struct AudioState;
  }

  // Audioの[]が返す、play()で鳴らしたもの(再生)1つ
  // 使えない番号では警告を出して何もしない
  class PlayingAudio
  {
  public:
    // 絞り方はAudioのstop()、pause()、resume()と同じ
    void stop();

    // 止めた位置を覚え、resume()でそこから鳴らす
    void pause();
    void resume();

    // 受け付ける値はAudioのseek()と同じ
    void seek(Seconds time);

    // pause()している音もtrue
    // 鳴り終わった番号、空き番、範囲外、-1でも、警告を出さずにfalseを返す
    [[nodiscard]] bool isPlaying() const;

    // 今の再生位置で、ファイルの中の時間(秒)
    // 速度が200%なら、実際の1秒で2秒進む
    // ループで先頭に戻ると0に戻る
    // 番号が使えないときは警告を出して0を返す
    [[nodiscard]] double getPosition() const;

    // ここから下のゲッターは、番号が使えないときは0かfalseを返す
    // セッターはこの再生の値だけを書き換え、Audioの番号なしの値と掛け算はしない
    // 受け付ける値はAudioの同じ名前のセッターと同じ

    [[nodiscard]] double getVolume() const;
    Change setVolume(double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setVolume(T) = delete;

    [[nodiscard]] bool isMuted() const;
    void setMute(bool muted);
    // 番号などの数がtrueやfalseとして扱われないよう、bool以外を渡すとコンパイルエラーにする
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setMute(T) = delete;

    [[nodiscard]] bool isLoop() const;
    void setLoop(bool loop);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setLoop(T) = delete;

    [[nodiscard]] double getSpeed() const;
    SpeedChange setSpeed(double percent);

    template <std::same_as<bool> T>
    SpeedChange setSpeed(T) = delete;

    [[nodiscard]] double getPitch() const;
    Change setPitch(double percent);
    Change setPitch(Octaves octaves);

    template <std::same_as<bool> T>
    Change setPitch(T) = delete;

    [[nodiscard]] double getPan() const;
    Change setPan(double position);

    template <std::same_as<bool> T>
    Change setPan(T) = delete;

    [[nodiscard]] double getLowPass() const;
    Change setLowPass(double hertz);
    void setLowPass(NoLimit);

    template <std::same_as<bool> T>
    Change setLowPass(T) = delete;

    [[nodiscard]] double getHighPass() const;
    Change setHighPass(double hertz);
    void setHighPass(NoLimit);

    template <std::same_as<bool> T>
    Change setHighPass(T) = delete;

    [[nodiscard]] double getDelayTime() const;
    Change setDelayTime(Milliseconds time);

    [[nodiscard]] double getDelayFeedback() const;
    Change setDelayFeedback(double percent);

    template <std::same_as<bool> T>
    Change setDelayFeedback(T) = delete;

    [[nodiscard]] double getReverbSize() const;
    Change setReverbSize(double percent);

    template <std::same_as<bool> T>
    Change setReverbSize(T) = delete;

    [[nodiscard]] double getReverbMix() const;
    Change setReverbMix(double percent);

    template <std::same_as<bool> T>
    Change setReverbMix(T) = delete;

  private:
    friend class Audio;

    PlayingAudio(Internal::AudioState* state, int id) noexcept;

    Internal::AudioState* state_;
    int id_;
  };

  // 音1つ
  // play()で何回でも重ねて鳴らせ、鳴らしたもの(再生)ごとに番号と設定を持つ
  // 番号を[]で付けた関数はその再生だけに、番号を付けない関数は全ての再生にかかる
  // 音はLoopCtrl::update()のたびに1周期分ずつ作るので、LoopCtrlが要る
  class Audio
  {
  public:
    // ファイルは最初のplay()で読む
    // 相対パスは実行ファイルの隣、パスを書いたcppのフォルダの順に探す
    // channelの参照を保存するだけなので、別のcppのグローバル変数のチャンネルでもよい
    // std::arrayなどに{ }で並べて入れられるよう、explicitにしない
    Audio(Channel& channel, AssetPath path);

    virtual ~Audio();

    // 読むファイル、つなぐチャンネル、これから鳴らすものの設定を写し、鳴っている音は写さない
    Audio(const Audio& other);
    Audio& operator=(const Audio& other);

    // 鳴っている音を、番号ごと移す
    // 移した後の元の変数は、代入し直すまで使えない
    Audio(Audio&& other) noexcept;
    Audio& operator=(Audio&& other) noexcept;

    // 呼ぶたびに最初から1つ鳴らし、0から始まる番号を返す
    // 鳴っている途中に呼ぶと、最初から鳴らし直すのではなく重ねて鳴る
    // stop()するか最後まで鳴り終わるまで鳴り続け、終わった番号は空き番になる
    // 鳴らしたものは、その時点の、これから鳴らすものの設定から始まる
    // ウインドウが開いているかどうかに関係なく鳴る
    // 読み込みに失敗したときと、チャンネルが消えた後は-1を返す
    virtual int play();

    // 鳴っている全てにかかり、何も鳴っていなくても警告を出さない
    // プツッと鳴らないよう約10msかけて絞って止め、isPlaying()は呼んだ時点でfalseになる
    virtual void stop();

    // 止めた位置を覚え、resume()でそこから鳴らす
    // どちらもプツッと鳴らないよう、約10msかけて絞る・戻す
    virtual void pause();
    virtual void resume();

    // 鳴っている全ての再生位置を、time秒動かす
    // 正の値で進み、負の値で戻る
    // 単位のない数値は秒として受け取り、500_msのようにミリ秒でも渡せる
    // 先頭より前へ戻したときは、ループしない音は0から鳴らし、ループする音は末尾の側へ回り込む
    // 末尾を越えたときは、ループしない音は最後まで鳴ったときと同じ扱いになり、ループする音は越えた分だけ先頭から回り込む
    // pause()している音も動かせる
    // 前の音を約10msかけて絞ってから飛び、飛んだ先の音を約10msかけて戻すので、プツッと鳴らない
    // NaNと無限大は警告を出して何もしない
    virtual void seek(Seconds time);

    // 1つでも鳴っていればtrue
    // pause()している音も、鳴っているものとして数える
    // DelayとReverbの響きは、最後まで鳴らした後も消えるまで鳴り、その間も鳴っているものとして数える
    [[nodiscard]] virtual bool isPlaying() const;

    // 次のplay()が返す番号
    // play()が失敗したときは番号を使わないので、次に成功したplay()がこの番号を返す
    [[nodiscard]] virtual int getNextId() const;

    // ここから下の設定は、ゲッターが、これから鳴らすものの値を返す
    // セッターは、これから鳴らすものの値と、鳴っている全ての値を変える
    // 何も鳴っていないときも警告を出さない

    // 0から100の%で、最初は100
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getVolume() const;

    // 聞こえる音量は、チャンネルの音量との掛け算になる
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

    // 最初はfalse
    [[nodiscard]] virtual bool isLoop() const;

    // trueなら、最後まで鳴ったら最初に戻って繰り返す
    // 繰り返している途中でfalseにすると、今の1回を最後まで鳴らしてから止まる
    virtual void setLoop(bool loop);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setLoop(T) = delete;

    // 本来の速さに対する%で、最初は100
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getSpeed() const;

    // 150で1.5倍の速さ、50で半分の速さになる
    // 何も付けなければ高さも一緒に変わり、.keepPitch()を付けると高さを保つ
    // .keepPitch()を付けたかどうかは、呼んだ時点で切り替わる
    // 聞こえる速さは、チャンネルの速度との掛け算になる
    // 1〜10000の外の値、NaN、無限大は警告を出して何もしない
    virtual SpeedChange setSpeed(double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    SpeedChange setSpeed(T) = delete;

    // 本来の高さに対する%で、最初は100
    // オクターブで渡したときも%で返す
    [[nodiscard]] virtual double getPitch() const;

    // 速さを変えずに高さを変える
    // 200で1オクターブ上、50で1オクターブ下になり、1_octのようにオクターブでも渡せる
    // .smooth()を付けたときは、%の値が一定の割合で変わる
    // 聞こえる高さは、チャンネルの高さと、.keepPitch()なしで変えた速度との掛け算になる
    // %にして1〜10000の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setPitch(double percent);
    virtual Change setPitch(Octaves octaves);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setPitch(T) = delete;

    // ここから下はエフェクト
    // この音のものをかけた後に、チャンネルのものがかかる
    // 音量とミュートはエフェクトの後に掛かる
    // DelayとReverbの響きは、最後まで鳴らした後も、16ビットの音で表せない大きさ(約-90dB)になるまで鳴る
    // stop()は響きごと止める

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

    // play()が返した番号で、鳴らしたもの1つを操作する
    [[nodiscard]] virtual PlayingAudio operator[](int id);

  private:
    std::unique_ptr<Internal::AudioState> state_;
  };
}
