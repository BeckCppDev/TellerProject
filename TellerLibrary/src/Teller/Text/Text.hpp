#pragma once

#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Pixels.hpp>

#include <memory>
#include <string_view>

namespace Teller
{
  class Font;
  class Text;

  namespace Internal
  {
    struct TextState;
  }

  // Textの[]が返す、draw()で出した文1つ
  // 使えない番号では警告を出して何もしない
  class DrawnText
  {
  public:
    void erase();

    // フォントの寄せ方で決めた、文全体を囲む箱の点の位置
    // 画面の中央が0で、xは右、yは上が正
    // 番号が使えないときは0を返す
    [[nodiscard]] double getX() const;
    [[nodiscard]] double getY() const;

    // NaNと無限大は警告を出して何もしない
    Change setX(Pixels x);
    Change setY(Pixels y);

    // 最後の文字と、その後ろの[wait]まで出し終えたらtrue
    // 番号が使えないときはfalseを返す
    [[nodiscard]] bool isFinished() const;

    // 残りの文字を一度に出し、文字送りを終える
    void skip();

    // 1文字目から出し直す
    void restart();

  private:
    friend class Text;

    DrawnText(Internal::TextState* state, int id) noexcept;

    Internal::TextState* state_;
    int id_;
  };

  // 画面に出す文1つ
  // 同じ文をdraw()で何個でも出せ、出したものごとに位置と文字送りの進み具合を持つ
  // 見た目はフォントの設定を描くたびに読み、文字列の中のタグはフォントの設定より優先される
  class Text
  {
  public:
    // 文字列はUTF-8として読み、\nで改行する
    // fontの参照を保存するだけなので、別のcppのグローバル変数のフォントでもよい
    // std::arrayなどに{ }で並べて入れられるよう、explicitにしない
    Text(Font& font, std::string_view text);

    virtual ~Text();

    // 文字列とつなぐフォントだけを写し、draw()で出しているものは写さない
    Text(const Text& other);
    Text& operator=(const Text& other);

    // draw()で出しているものを、番号ごと移す
    // 移した後の元の変数は、代入し直すまで使えない
    Text(Text&& other) noexcept;
    Text& operator=(Text&& other) noexcept;

    // 呼ぶたびに1つ出し、0から始まる番号を返す
    // 出したものはerase()するまで出続け、位置は画面の中央から、文字送りは1文字目から始まる
    // フォントを読めなかったときと、フォントや層が消えた後は-1を返す
    virtual int draw();

    // 出ている全てを消す
    virtual void erase();

    // 出ている全てを動かす
    // .smooth()を付けたときは、それぞれが今の位置から同じ時間をかけて向かう
    // 何も出ていないときと、NaNと無限大は、警告を出して何もしない
    virtual Change setX(Pixels x);
    virtual Change setY(Pixels y);

    // 出ている全ての文字送りが終わったらtrue
    // 何も出ていないときは、警告を出してfalseを返す
    [[nodiscard]] virtual bool isFinished() const;

    // 出ている全てにかかる
    // 何も出ていないときは、警告を出して何もしない
    virtual void skip();
    virtual void restart();

    // draw()が返した番号で、出したもの1つを操作する
    [[nodiscard]] virtual DrawnText operator[](int id);

  private:
    std::unique_ptr<Internal::TextState> state_;
  };
}
