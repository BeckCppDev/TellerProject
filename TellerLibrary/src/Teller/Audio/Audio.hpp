#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Smooth/Change.hpp>

#include <concepts>
#include <memory>

namespace Teller
{
  class Channel;

  namespace Internal
  {
    struct AudioState;
  }

  // 音1つ
  // play()で何回でも重ねて鳴らせ、鳴らしたもの(再生)ごとに番号と設定を持つ
  // 番号を渡す関数はその再生だけに、番号を渡さない関数は全ての再生にかかる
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

    // 番号なしは鳴っている全てにかかり、何も鳴っていなくても警告を出さない
    // 番号付きは、使えない番号では警告を出して何もしない
    virtual void stop();
    virtual void stop(int id);

    // 止めた位置を覚え、resume()でそこから鳴らす
    virtual void pause();
    virtual void pause(int id);
    virtual void resume();
    virtual void resume(int id);

    // 1つでも鳴っていればtrue
    // pause()している音も、鳴っているものとして数える
    [[nodiscard]] virtual bool isPlaying() const;

    // 鳴り終わった番号、空き番、範囲外、-1でも、警告を出さずにfalseを返す
    [[nodiscard]] virtual bool isPlaying(int id) const;

    // 次のplay()が返す番号
    // play()が失敗したときは番号を使わないので、次に成功したplay()がこの番号を返す
    [[nodiscard]] virtual int getNextId() const;

    // ここから下の設定は、番号なしのゲッターが、これから鳴らすものの値を返す
    // 番号付きのゲッターはその再生の値を返し、使えない番号では警告を出して0かfalseを返す
    // 番号なしのセッターは、これから鳴らすものの値と、鳴っている全ての値を変える
    // 番号付きのセッターはその再生の値だけを変え、使えない番号では警告を出して何もしない

    // 0から100の%で、最初は100
    // .smooth()で変えている途中は途中の値を返す
    [[nodiscard]] virtual double getVolume() const;
    [[nodiscard]] virtual double getVolume(int id) const;

    // 聞こえる音量は、チャンネルの音量との掛け算になる
    // 0〜100の外の値、NaN、無限大は警告を出して何もしない
    virtual Change setVolume(double percent);
    virtual Change setVolume(int id, double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setVolume(T) = delete;
    template <std::same_as<bool> T>
    Change setVolume(int id, T) = delete;

    // 最初はfalse
    [[nodiscard]] virtual bool isMuted() const;
    [[nodiscard]] virtual bool isMuted(int id) const;

    // 音量の設定は変えずに無音にする
    virtual void setMute(bool muted);
    virtual void setMute(int id, bool muted);

    // 最初はfalse
    [[nodiscard]] virtual bool isLoop() const;
    [[nodiscard]] virtual bool isLoop(int id) const;

    // trueなら、最後まで鳴ったら最初に戻って繰り返す
    // 繰り返している途中でfalseにすると、今の1回を最後まで鳴らしてから止まる
    virtual void setLoop(bool loop);
    virtual void setLoop(int id, bool loop);

  private:
    std::unique_ptr<Internal::AudioState> state_;
  };
}
