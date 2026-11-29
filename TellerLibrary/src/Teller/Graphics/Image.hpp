#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Pixels.hpp>

#include <initializer_list>
#include <memory>

namespace Teller
{
  class Layer;

  namespace Internal
  {
    struct ImageState;
  }

  // Imageの[]が返す、draw()で出したもの1つ
  // 使えない番号では警告を出して何もしない
  class DrawnImage
  {
  public:
    void erase();

    // 画像の中心の位置
    // 画面の中央が0で、xは右、yは上が正
    // 番号が使えないときは0を返す
    [[nodiscard]] double getX() const;
    [[nodiscard]] double getY() const;

    // NaNと無限大は警告を出して何もしない
    Change setX(Pixels x);
    Change setY(Pixels y);

  private:
    friend class Image;

    DrawnImage(Internal::ImageState* state, int id) noexcept;

    Internal::ImageState* state_;
    int id_;
  };

  // 画像1つ
  // コマを複数持てて、同じ画像をdraw()で何個でも出せる
  class Image
  {
  public:
    // ファイルは最初のdraw()で読む
    // 相対パスは実行ファイルの隣、パスを書いたcppのフォルダの順に探す
    // std::arrayなどに{ }で並べて入れられるよう、explicitにしない
    Image(Layer& layer, AssetPath path);

    // コマのパスを{ }で並べ、最初のコマを0番とする
    Image(Layer& layer, std::initializer_list<ListedAssetPath> paths);

    virtual ~Image();

    // 読むファイルとつなぐ層だけを写し、draw()で出しているものは写さない
    Image(const Image& other);
    Image& operator=(const Image& other);

    // draw()で出しているものを、番号ごと移す
    // 移した後の元の変数は、代入し直すまで使えない
    Image(Image&& other) noexcept;
    Image& operator=(Image&& other) noexcept;

    // 呼ぶたびに1つ出し、0から始まる番号を返す
    // 出したものはerase()するまで出続け、位置は画面の中央から始まる
    // 読み込みに失敗したときと、層が消えた後は-1を返す
    virtual int draw();

    // 出ている全てを消す
    virtual void erase();

    // 出ている全てを動かす
    // .smooth()を付けたときは、それぞれが今の位置から同じ時間をかけて向かう
    // 何も出ていないときと、NaNと無限大は、警告を出して何もしない
    virtual Change setX(Pixels x);
    virtual Change setY(Pixels y);

    // draw()が返した番号で、出したもの1つを操作する
    [[nodiscard]] virtual DrawnImage operator[](int id);

  private:
    std::unique_ptr<Internal::ImageState> state_;
  };
}
