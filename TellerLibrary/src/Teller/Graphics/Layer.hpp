#pragma once

#include <memory>

namespace Teller
{
  class Image;
  class Text;
  class Window;

  namespace Internal
  {
    struct LayerState;
  }

  // 層の中で、出ている画像と文を重ねる順
  enum class Order
  {
    // yが小さいもの(画面の下にあるもの)ほど手前に描く
    // 比べるのは描くものの中央下の点で、yが同じなら後にdraw()したものが手前
    byY,

    // draw()を呼んだ順に重ね、後に呼んだものが手前
    byDraw,
  };

  // 画像と文を描く層
  // 同じWindowにつないだ層は、作った順に奥から重なる
  // 別々のcppのグローバル変数の層は作られる順が決まらないので、思った順に重ならないことがある
  class Layer
  {
  public:
    // windowの参照を保存するだけなので、windowはopen()の前でもよい
    explicit Layer(const Window& window);
    virtual ~Layer();

    // 層の中の画像と文が参照するので、コピーと移動を禁止する
    Layer(const Layer&) = delete;
    Layer& operator=(const Layer&) = delete;

    // 最初はOrder::byY
    [[nodiscard]] virtual Order getOrder() const;
    virtual void setOrder(Order order);

  private:
    friend class Image;
    friend class Text;

    // ImageとTextにはweak_ptrで渡し、層の破棄を知らせる
    std::shared_ptr<Internal::LayerState> state_;
  };
}
