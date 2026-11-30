#pragma once

#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Number.hpp>
#include <Teller/Units/Pixels.hpp>

#include <array>
#include <concepts>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Teller
{
  class Font;
  class Text;

  namespace Internal
  {
    struct TextState;

    // setValues()とsetValueAt()が受け付ける数値と文字列
    template <class T>
    concept TextValue = Number<T> || std::convertible_to<const T&, std::string_view>;

    // 小数は元の値に戻せる一番短い桁数で、指数を使わずに書く
    // NaNと無限大は値を返さない
    [[nodiscard]] std::optional<std::string> numberText(long long value);
    [[nodiscard]] std::optional<std::string> numberText(unsigned long long value);
    [[nodiscard]] std::optional<std::string> numberText(float value);
    [[nodiscard]] std::optional<std::string> numberText(double value);

    template <TextValue T>
    [[nodiscard]] std::optional<std::string> valueText(const T& value)
    {
      // doubleに広げると0.1fが0.10000000149011612になる
      if constexpr (std::same_as<T, float>)
      {
        return numberText(value);
      }
      else if constexpr (std::floating_point<T>)
      {
        return numberText(static_cast<double>(value));
      }
      else if constexpr (std::signed_integral<T>)
      {
        return numberText(static_cast<long long>(value));
      }
      else if constexpr (std::unsigned_integral<T>)
      {
        return numberText(static_cast<unsigned long long>(value));
      }
      else
      {
        return std::string(std::string_view(value));
      }
    }
  }

  // Textの[]が返す、draw()で出した文1つ
  // 使えない番号では警告を出して何もしない
  class DrawnText
  {
  public:
    void erase();

    // draw()で出してから消していなければtrue
    // 使えない番号でも警告を出さずにfalseを返す
    [[nodiscard]] bool isDrawn() const;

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

    // {}と同じ数の値で、前から順に置き換える
    // 数が合わないとき、NaNと無限大は、警告を出して何もしない
    // 文字送りの途中で変えても、出した文字の数は変わらない
    template <Internal::TextValue... Values>
    void setValues(const Values&... values)
    {
      const std::array<std::optional<std::string>, sizeof...(Values)> texts{ Internal::valueText(values)... };
      setValueList(texts);
    }

    // index番目(0から)の{}だけを置き換える
    // indexに合う{}がないとき、NaNと無限大は、警告を出して何もしない
    template <Internal::TextValue T>
    void setValueAt(int index, const T& value)
    {
      setValueItem(index, Internal::valueText(value));
    }

  private:
    friend class Text;

    DrawnText(Internal::TextState* state, int id) noexcept;

    // 値がないものはNaNか無限大
    void setValueList(std::span<const std::optional<std::string>> values);
    void setValueItem(int index, const std::optional<std::string>& value);

    Internal::TextState* state_;
    int id_;
  };

  // 画面に出す文1つ
  // 同じ文をdraw()で何個でも出せ、出したものごとに位置と文字送りの進み具合と{}の値を持つ
  // 見た目はフォントの設定を描くたびに読み、文字列の中のタグはフォントの設定より優先される
  class Text
  {
  public:
    // 文字列はUTF-8として読み、\nで改行する
    // {と}の間に書いたものは{}の初期値になる
    // fontの参照を保存するだけなので、別のcppのグローバル変数のフォントでもよい
    // std::arrayなどに{ }で並べて入れられるよう、explicitにしない
    Text(Font& font, std::string_view text);

    virtual ~Text();

    // 文字列、つなぐフォント、これから出すものの位置と{}の値を写し、draw()で出しているものは写さない
    Text(const Text& other);
    Text& operator=(const Text& other);

    // draw()で出しているものを、番号ごと移す
    // 移した後の元の変数は、代入し直すまで使えない
    Text(Text&& other) noexcept;
    Text& operator=(Text&& other) noexcept;

    // 呼ぶたびに1つ出し、0から始まる番号を返す
    // 出したものはerase()するまで出続け、文字送りは1文字目から始まる
    // 位置と{}の値は、その時点の、これから出すものの値から始まる
    // 番号なしのsetX()とsetY()を.smooth()で変えている途中なら、出したものもほかと同じ時刻に目標へ着く
    // フォントを読めなかったときと、フォントや層が消えた後は-1を返す
    virtual int draw();

    // 出ている全てを消す
    virtual void erase();

    // 1つでも出ていればtrue
    // 何も出ていなくても警告を出さない
    [[nodiscard]] virtual bool isDrawn() const;

    // 次のdraw()が返す番号
    // draw()が失敗したときは番号を使わないので、次に成功したdraw()がこの番号を返す
    [[nodiscard]] virtual int getNextId() const;

    // これから出すものの位置で、最初は0
    [[nodiscard]] virtual double getX() const;
    [[nodiscard]] virtual double getY() const;

    // これから出すものの位置と、出ている全てを動かす
    // 何も出ていないときも警告を出さない
    // .smooth()を付けたときは、それぞれが今の位置から同じ時間をかけて向かう
    // NaNと無限大は警告を出して何もしない
    virtual Change setX(Pixels x);
    virtual Change setY(Pixels y);

    // 出ている全ての文字送りが終わったらtrue
    // 何も出ていないときは、警告を出してfalseを返す
    [[nodiscard]] virtual bool isFinished() const;

    // 出ている全てにかかる
    // 何も出ていないときは、警告を出して何もしない
    virtual void skip();
    virtual void restart();

    // これから出すものと出ている全ての{}を、{}と同じ数の値で前から順に置き換える
    // 何も出ていないときも警告を出さない
    // 数が合わないとき、NaNと無限大は、警告を出して何もしない
    template <Internal::TextValue... Values>
    void setValues(const Values&... values)
    {
      const std::array<std::optional<std::string>, sizeof...(Values)> texts{ Internal::valueText(values)... };
      setValueList(texts);
    }

    // これから出すものと出ている全てのindex番目(0から)の{}だけを置き換える
    // 何も出ていないときも警告を出さない
    // indexに合う{}がないとき、NaNと無限大は、警告を出して何もしない
    template <Internal::TextValue T>
    void setValueAt(int index, const T& value)
    {
      setValueItem(index, Internal::valueText(value));
    }

    // draw()が返した番号で、出したもの1つを操作する
    [[nodiscard]] virtual DrawnText operator[](int id);

  protected:
    // テンプレートは仮想関数にできないので、setValues()とsetValueAt()はこちらを呼ぶ
    // 値がないものはNaNか無限大
    virtual void setValueList(std::span<const std::optional<std::string>> values);
    virtual void setValueItem(int index, const std::optional<std::string>& value);

  private:
    std::unique_ptr<Internal::TextState> state_;
  };
}
