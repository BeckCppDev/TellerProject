#include <Teller/Graphics/Layer.hpp>

#include <Graphics/LayerState.hpp>

#include <algorithm>
#include <optional>

namespace Teller::Internal {
namespace {
std::vector<LayerState *> &layers() {
  // 破棄順対策
  static auto *instance = new std::vector<LayerState *>;
  return *instance;
}

std::uint64_t drawSequence = 0;

// sortByYの比較値
// 回転は対象外(重ね順のちらつき防止)
double bottomOf(const ImageToRender &image) {
  return image.look.y - (1.0 - anchorRatio(image.drawn->anchor).y) *
                            scaledHeight(*image.drawn, image.look);
}

double bottomOf(const TextLook &look) {
  return look.y - (1.0 - anchorRatio(look.anchor).y) * look.height;
}
} // namespace

LayerState::LayerState(const Window &window) : window(&window) {
  layers().push_back(this);
}

LayerState::~LayerState() { std::erase(layers(), this); }

const std::vector<LayerState *> &allLayers() { return layers(); }

std::uint64_t nextDrawSequence() { return drawSequence++; }

std::vector<ItemToRender> drawingOrder(const LayerState &layer, double alpha) {
  std::vector<ItemToRender> order;
  order.reserve(layer.drawn.size());
  for (const LayerItem &item : layer.drawn) {
    if (const DrawnImageState *const *image =
            std::get_if<DrawnImageState *>(&item)) {
      const ImageToRender render{.drawn = *image,
                                 .look = lookAt(**image, alpha)};
      order.push_back({.item = render,
                       .bottom = bottomOf(render),
                       .sequence = (*image)->sequence});
      continue;
    }
    const DrawnTextState *text = std::get<DrawnTextState *>(item);
    const std::optional<TextLook> look = lookAt(*text, alpha);
    if (!look) {
      continue;
    }
    order.push_back({.item = TextToRender{.drawn = text, .look = *look},
                     .bottom = bottomOf(*look),
                     .sequence = text->sequence});
  }

  if (!layer.sortByY) {
    return order;
  }

  // 同じyなら描画順
  std::ranges::sort(order, [](const ItemToRender &a, const ItemToRender &b) {
    if (a.bottom != b.bottom) {
      return a.bottom > b.bottom;
    }
    return a.sequence < b.sequence;
  });
  return order;
}

void rememberLayerLooks() {
  for (LayerState *layer : layers()) {
    for (const LayerItem &item : layer->drawn) {
      if (DrawnImageState *const *image =
              std::get_if<DrawnImageState *>(&item)) {
        (*image)->previous = currentLook(**image);
        (*image)->hasPrevious = true;
      }
    }
  }
}

void disconnectLayers(const Window *window) {
  for (LayerState *layer : layers()) {
    if (layer->window == window) {
      layer->window = nullptr;
    }
  }
}
} // namespace Teller::Internal

namespace Teller {
// windowの参照禁止(初期化順対策)
Layer::Layer(const Window &window)
    : state_(std::make_shared<Internal::LayerState>(window)) {}

Layer::~Layer() = default;

bool Layer::isSortByY() const { return state_->sortByY; }

void Layer::setSortByY(bool sort) { state_->sortByY = sort; }
} // namespace Teller
