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

  // 奥から手前の順
  std::vector<const DrawnImageState*> drawingOrder(const LayerState& layer);

  // Windowが消える前に、つないだ全ての層を切り離す
  void disconnectLayers(const Window* window);
}
