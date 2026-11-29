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
    double bottomOf(const ImageToRender& image)
    {
      return image.look.y - (1.0 - anchorRatio(image.drawn->anchor).y) * scaledHeight(*image.drawn, image.look);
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

  std::vector<ImageToRender> drawingOrder(const LayerState& layer, double alpha)
  {
    // 描く値は並べ替える前に1回だけ求める
    std::vector<ImageToRender> order;
    order.reserve(layer.drawn.size());
    for (const DrawnImageState* drawn : layer.drawn)
    {
      order.push_back({ .drawn = drawn, .look = lookAt(*drawn, alpha) });
    }

    if (layer.order == Order::byDraw)
    {
      return order;
    }

    // yが大きいものから描き、yが同じならdraw()を呼んだ順に描く
    // 通しの番号は重ならないので、並びは毎回同じになる
    std::ranges::sort(order, [](const ImageToRender& a, const ImageToRender& b)
    {
      const double aBottom = bottomOf(a);
      const double bBottom = bottomOf(b);
      if (aBottom != bBottom)
      {
        return aBottom > bBottom;
      }
      return a.drawn->sequence < b.drawn->sequence;
    });
    return order;
  }

  void rememberLayerLooks()
  {
    for (LayerState* layer : layers())
    {
      for (DrawnImageState* drawn : layer->drawn)
      {
        drawn->previous = currentLook(*drawn);
        drawn->hasPrevious = true;
      }
    }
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
