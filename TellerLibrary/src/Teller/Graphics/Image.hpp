#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Anchor.hpp>
#include <Teller/Units/Degrees.hpp>
#include <Teller/Units/Pixels.hpp>

#include <concepts>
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

    // draw()で出してから消していなければtrueで、setVisible(false)で見えなくしていてもtrue
    // 使えない番号でも警告を出さずにfalseを返す
    [[nodiscard]] bool isDrawn() const;

    // 寄せ方の点の位置
    // 画面の中央が0で、xは右、yは上が正
    // 番号が使えないときは0を返す
    [[nodiscard]] double getX() const;
    [[nodiscard]] double getY() const;

    // NaNと無限大は警告を出して何もしない
    Change setX(Pixels x);
    Change setY(Pixels y);

    // 拡大率(%)で、100が元の大きさ
    // 最初は100で、番号が使えないときは0を返す
    [[nodiscard]] double getScaleX() const;
    [[nodiscard]] double getScaleY() const;

    // 寄せ方の点を中心に拡大する
    // 0未満、NaN、無限大は警告を出して何もしない
    Change setScaleX(double percent);
    Change setScaleY(double percent);

    // trueが1%として扱われないようboolを弾く
    template <std::same_as<bool> T>
    Change setScaleX(T) = delete;
    template <std::same_as<bool> T>
    Change setScaleY(T) = delete;

    // 度で、時計回りが正
    // 360で割った余りにせず、設定した値を返す
    // 最初は0で、番号が使えないときは0を返す
    [[nodiscard]] double getRotation() const;

    // 寄せ方の点を中心に回す
    // NaNと無限大は警告を出して何もしない
    Change setRotation(Degrees angle);

    // 濃さ(0〜100)で、0なら見えない
    // 最初は100で、番号が使えないときは0を返す
    [[nodiscard]] double getOpacity() const;

    // 0〜100の外の値、NaN、無限大は警告を出して何もしない
    Change setOpacity(double percent);

    template <std::same_as<bool> T>
    Change setOpacity(T) = delete;

    // setOpacity()の濃さとは別に持つ
    // 最初はtrueで、番号が使えないときはfalseを返す
    [[nodiscard]] bool isVisible() const;
    void setVisible(bool visible);
    // 番号などの数がtrueやfalseとして扱われないよう、bool以外を渡すとコンパイルエラーにする
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setVisible(T) = delete;

    // 描く範囲は変えずに絵だけを裏返す
    // 最初はfalseで、番号が使えないときはfalseを返す
    [[nodiscard]] bool isFlipX() const;
    [[nodiscard]] bool isFlipY() const;
    void setFlipX(bool flip);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setFlipX(T) = delete;
    void setFlipY(bool flip);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setFlipY(T) = delete;

    // setX()とsetY()の位置に合わせる箱の点で、拡大と回転の中心にもなる
    // 最初と、番号が使えないときはAnchor::center
    [[nodiscard]] Anchor getAnchor() const;
    void setAnchor(Anchor anchor);

    // 最初のコマが0
    // 最初と、番号が使えないときは0を返す
    [[nodiscard]] int getFrame() const;

    // 範囲外の番号は警告を出して今のコマのままにする
    void setFrame(int frame);

    // 番号が使えないときは0を返す
    [[nodiscard]] int getFrameCount() const;

    // 拡大する前の、表示しているコマの大きさ
    // 番号が使えないときは0を返す
    [[nodiscard]] int getWidth() const;
    [[nodiscard]] int getHeight() const;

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

    // 読むファイル、つなぐ層、これから出すものの値を写し、draw()で出しているものは写さない
    Image(const Image& other);
    Image& operator=(const Image& other);

    // draw()で出しているものを、番号ごと移す
    // 移した後の元の変数は、代入し直すまで使えない
    Image(Image&& other) noexcept;
    Image& operator=(Image&& other) noexcept;

    // 呼ぶたびに1つ出し、0から始まる番号を返す
    // 出したものはerase()するまで出続け、その時点の、これから出すものの値から始まる
    // 番号なしのセッターを.smooth()で変えている途中なら、出したものもほかと同じ時刻に目標へ着く
    // 読み込みに失敗したときと、層が消えた後は-1を返す
    virtual int draw();

    // 出ている全てを消す
    virtual void erase();

    // 1つでも出ていればtrue
    // 何も出ていなくても警告を出さない
    [[nodiscard]] virtual bool isDrawn() const;

    // 次のdraw()が返す番号
    // draw()が失敗したときは番号を使わないので、次に成功したdraw()がこの番号を返す
    [[nodiscard]] virtual int getNextId() const;

    // 番号なしのゲッターは、これから出すものの値を返す
    // 最初の値はDrawnImageの同じ名前のゲッターと同じ
    [[nodiscard]] virtual double getX() const;
    [[nodiscard]] virtual double getY() const;
    [[nodiscard]] virtual double getScaleX() const;
    [[nodiscard]] virtual double getScaleY() const;
    [[nodiscard]] virtual double getRotation() const;
    [[nodiscard]] virtual double getOpacity() const;
    [[nodiscard]] virtual bool isVisible() const;
    [[nodiscard]] virtual bool isFlipX() const;
    [[nodiscard]] virtual bool isFlipY() const;
    [[nodiscard]] virtual Anchor getAnchor() const;
    [[nodiscard]] virtual int getFrame() const;

    // 番号なしのセッターは、これから出すものの値と、出ている全てを変える
    // 何も出ていないときも警告を出さない
    // .smooth()を付けたときは、それぞれが今の位置から同じ時間をかけて向かう
    // NaNと無限大は警告を出して何もしない
    virtual Change setX(Pixels x);
    virtual Change setY(Pixels y);

    // 受け付ける値はDrawnImageの同じ名前のセッターと同じ
    virtual Change setScaleX(double percent);
    virtual Change setScaleY(double percent);
    template <std::same_as<bool> T>
    Change setScaleX(T) = delete;
    template <std::same_as<bool> T>
    Change setScaleY(T) = delete;

    virtual Change setRotation(Degrees angle);

    virtual Change setOpacity(double percent);
    template <std::same_as<bool> T>
    Change setOpacity(T) = delete;

    virtual void setVisible(bool visible);
    // 番号などの数がtrueやfalseとして扱われないよう、bool以外を渡すとコンパイルエラーにする
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setVisible(T) = delete;
    virtual void setFlipX(bool flip);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setFlipX(T) = delete;
    virtual void setFlipY(bool flip);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setFlipY(T) = delete;
    virtual void setAnchor(Anchor anchor);
    virtual void setFrame(int frame);

    // draw()が返した番号で、出したもの1つを操作する
    [[nodiscard]] virtual DrawnImage operator[](int id);

  private:
    std::unique_ptr<Internal::ImageState> state_;
  };
}
