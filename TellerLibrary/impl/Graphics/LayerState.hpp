#pragma once

#include <Teller/Graphics/Layer.hpp>

#include <Graphics/ImageState.hpp>

#include <vector>

namespace Teller::Internal
{
  struct LayerState
  {
    // 作った順に登録する
    explicit LayerState(const Window& window);
    ~LayerState();

    LayerState(const LayerState&) = delete;
    LayerState& operator=(const LayerState&) = delete;

    // Windowが先に消えるとnullptr
    // 比べるだけで中身には触れない
    const Window* window;

    Order order = Order::byY;

    // draw()を呼んだ順に並べ、重なる順には描くときに並べ替える
    std::vector<DrawnImageState*> drawn;
  };

  // 作った順
  const std::vector<LayerState*>& allLayers();

  // 描く画像と補間した値
  struct ImageToRender
  {
    const DrawnImageState* drawn;
    ImageLook look;
  };

  // 奥から手前の順
  // Order::byYも補間した値で並べる
  std::vector<ImageToRender> drawingOrder(const LayerState& layer, double alpha);

  // 全ての層の画像の今の値を、補間の前の値として覚える
  void rememberLayerLooks();

  // Windowが消える前に、つないだ全ての層を切り離す
  void disconnectLayers(const Window* window);
}
