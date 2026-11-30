#include <Teller/Graphics/Layer.hpp>

#include <Graphics/LayerState.hpp>

#include <algorithm>
#include <optional>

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

    // draw()を呼んだ順の通し番号
    std::uint64_t drawSequence = 0;

    // Order::byYで比べる中央下の点のy
    // 回し続けている画像の重なる順が入れ替わり続けないよう、回転は含めない
    double bottomOf(const ImageToRender& image)
    {
      return image.look.y - (1.0 - anchorRatio(image.drawn->anchor).y) * scaledHeight(*image.drawn, image.look);
    }

    // 文は、寄せ方の点から文全体を囲む箱の中央下の点を求める
    double bottomOf(const TextLook& look)
    {
      return look.y - (1.0 - anchorRatio(look.anchor).y) * look.height;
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

  std::uint64_t nextDrawSequence()
  {
    return drawSequence++;
  }

  std::vector<ItemToRender> drawingOrder(const LayerState& layer, double alpha)
  {
    // 描く値は並べ替える前に1回だけ求める
    std::vector<ItemToRender> order;
    order.reserve(layer.drawn.size());
    for (const LayerItem& item : layer.drawn)
    {
      if (const DrawnImageState* const* image = std::get_if<DrawnImageState*>(&item))
      {
        const ImageToRender render{ .drawn = *image, .look = lookAt(**image, alpha) };
        order.push_back({ .item = render, .bottom = bottomOf(render), .sequence = (*image)->sequence });
        continue;
      }
      const DrawnTextState* text = std::get<DrawnTextState*>(item);
      const std::optional<TextLook> look = lookAt(*text, alpha);
      if (!look)
      {
        continue;
      }
      order.push_back({ .item = TextToRender{ .drawn = text, .look = *look }, .bottom = bottomOf(*look), .sequence = text->sequence });
    }

    if (layer.order == Order::byDraw)
    {
      return order;
    }

    // yが大きいものから描き、yが同じならdraw()を呼んだ順に描く
    // 通しの番号は重ならないので、並びは毎回同じになる
    std::ranges::sort(order, [](const ItemToRender& a, const ItemToRender& b)
    {
      if (a.bottom != b.bottom)
      {
        return a.bottom > b.bottom;
      }
      return a.sequence < b.sequence;
    });
    return order;
  }

  void rememberLayerLooks()
  {
    for (LayerState* layer : layers())
    {
      for (const LayerItem& item : layer->drawn)
      {
        if (DrawnImageState* const* image = std::get_if<DrawnImageState*>(&item))
        {
          (*image)->previous = currentLook(**image);
          (*image)->hasPrevious = true;
        }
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
