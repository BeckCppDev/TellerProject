#include <Teller/Graphics/Layer.hpp>

#include <Graphics/LayerState.hpp>

#include <algorithm>

namespace Teller::Internal
{
  namespace
  {
    // グローバルの層とWindowのデストラクタから呼ばれるので、破棄順に左右されないよう解放しない
    std::vector<LayerState*>& layers()
    {
      static auto* instance = new std::vector<LayerState*>;
      return *instance;
    }

    // Order::byYで比べる中央下の点のy
    // 回し続けている画像の重なる順が入れ替わり続けないよう、回転は含めない
    double bottomOf(const DrawnImageState& drawn)
    {
      return drawn.y - (1.0 - anchorRatio(drawn.anchor).y) * scaledHeight(drawn);
    }
  }

  LayerState::LayerState(const Window& window)
    : window(&window)
  {
    layers().push_back(this);
  }

  LayerState::~LayerState()
  {
    std::erase(layers(), this);
  }

  const std::vector<LayerState*>& allLayers()
  {
    return layers();
  }

  std::vector<const DrawnImageState*> drawingOrder(const LayerState& layer)
  {
    std::vector<const DrawnImageState*> order(layer.drawn.begin(), layer.drawn.end());

    if (layer.order == Order::byDraw)
    {
      return order;
    }

    // yが大きいものから描き、yが同じならdraw()を呼んだ順に描く
    // 通しの番号は重ならないので、並びは毎回同じになる
    std::ranges::sort(order, [](const DrawnImageState* a, const DrawnImageState* b)
    {
      const double aBottom = bottomOf(*a);
      const double bBottom = bottomOf(*b);
      if (aBottom != bBottom)
      {
        return aBottom > bBottom;
      }
      return a->sequence < b->sequence;
    });
    return order;
  }

  void disconnectLayers(const Window* window)
  {
    for (LayerState* layer : layers())
    {
      if (layer->window == window)
      {
        layer->window = nullptr;
      }
    }
  }
}

namespace Teller
{
  // グローバル変数の初期化から呼ばれるので、windowの中身には触れない
  Layer::Layer(const Window& window)
    : state_(std::make_shared<Internal::LayerState>(window))
  {
  }

  Layer::~Layer() = default;

  Order Layer::getOrder() const
  {
    return state_->order;
  }

  void Layer::setOrder(Order order)
  {
    state_->order = order;
  }
}
