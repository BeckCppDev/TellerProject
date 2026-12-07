#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Anchor.hpp>
#include <Teller/Units/Color.hpp>
#include <Teller/Units/Instant.hpp>
#include <Teller/Units/LettersPerSecond.hpp>
#include <Teller/Units/Pixels.hpp>

#include <concepts>
#include <memory>

namespace Teller
{
  class Layer;
  class Text;

  namespace Internal
  {
    struct FontState;
  }

  // フォントファイル1つと、その設定
  // 画面に文字を出すのはTextで、このフォントを使う文は全てつないだ層に描かれる
  // 設定は文を描くたびに読むので、変えるとこのフォントを使う全ての文に反映される
  class Font
  {
  public:
    // sizeは既定の大きさで、1emのピクセル数
    // 省くと16
    // 0以下、NaN、無限大、1000より大きい値は、警告を出して16にする
    // ファイルは、このフォントを使う文の最初のdraw()で読む
    // 相対パスは実行ファイルの隣、パスを書いたcppのフォルダの順に探す
    // layerの参照を保存するだけなので、別のcppのグローバル変数の層でもよい
    Font(Layer& layer, AssetPath path, Pixels size = 16);
    virtual ~Font();

    // 文が参照するので、コピーと移動を禁止する
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    // 1emのピクセル数
    [[nodiscard]] virtual double getSize() const;

    // 0以下、1000より大きい値、NaN、無限大は、警告を出して何もしない
    virtual Change setSize(Pixels size);

    // 1秒あたりの文字数
    // 最初と、一度に全部出すとき(Teller::instant)は0を返す
    [[nodiscard]] virtual double getSpeed() const;

    // 文字送りの速さで、[speed]のタグで囲んでいない部分に効く
    // 文を出している途中に変えると、まだ出していない文字から新しい速さになる
    // 0以下、NaN、無限大は、警告を出して何もしない
    // 一度に全部出しているときに.smooth()を付けると、時間をかけずにすぐ反映する
    virtual Change setSpeed(LettersPerSecond speed);

    // 文字送りをせず、一度に全部出す
    virtual void setSpeed(Instant);

    // 縁取りの太さのピクセル数で、最初は0(縁取りなし)
    [[nodiscard]] virtual int getOutline() const;

    // 小数は0の方向へ切り捨てる
    // 0未満、1000より大きい値、NaN、無限大は、警告を出して何もしない
    virtual Change setOutline(Pixels thickness);

    // 最初はColor::black
    [[nodiscard]] virtual Color getOutlineColor() const;
    virtual Change setOutlineColor(Color color);

    // falseなら、点の中心が文字の内側かどうかで塗る2値で描く
    // 最初はfalse
    [[nodiscard]] virtual bool isAntialias() const;
    virtual void setAntialias(bool antialias);
    // 番号などの数がtrueやfalseとして扱われないよう、bool以外を渡すとコンパイルエラーにする
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setAntialias(T) = delete;

    // 以下の4つは最初はfalseで、タグで外すことはできない
    // 太字は太さを大きさの10分の1だけ足す
    [[nodiscard]] virtual bool isBold() const;
    virtual void setBold(bool bold);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setBold(T) = delete;
    [[nodiscard]] virtual bool isItalic() const;
    virtual void setItalic(bool italic);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setItalic(T) = delete;
    [[nodiscard]] virtual bool isUnderline() const;
    virtual void setUnderline(bool underline);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setUnderline(T) = delete;
    [[nodiscard]] virtual bool isStrikethrough() const;
    virtual void setStrikethrough(bool strikethrough);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setStrikethrough(T) = delete;

    // 文全体を囲む箱のどの点を、文の位置(Text::setX()・setY())に合わせるか
    // 各行の横のそろえ方も、これに従う
    // 最初はAnchor::center
    [[nodiscard]] virtual Anchor getAnchor() const;
    virtual void setAnchor(Anchor anchor);

    // trueなら、文がゲーム画面の左右の端で見切れないよう折り返す
    // 幅は文の位置(Text::setX()の行き先)と寄せ方から決める
    // 寄せ方が左なら右の端まで、右なら左の端まで、中央なら近い方の端までの距離の2倍
    // 英語などは空白で、日本語は文字と文字の間で折り返し、読点や閉じ括弧などは行の先頭に置かない
    // 最初はfalse
    [[nodiscard]] virtual bool isWrap() const;
    virtual void setWrap(bool wrap);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setWrap(T) = delete;

  private:
    friend class Text;

    // Textにはweak_ptrで渡し、フォントの破棄を知らせる
    std::shared_ptr<Internal::FontState> state_;
  };
}
