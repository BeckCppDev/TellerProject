#pragma once

#include <Teller/Graphics/Layer.hpp>

#include <Graphics/ImageState.hpp>
#include <Text/TextState.hpp>

#include <cstdint>
#include <variant>
#include <vector>

namespace Teller::Internal {
// 描画中の画像か文
using LayerItem = std::variant<DrawnImageState *, DrawnTextState *>;

struct LayerState {
  explicit LayerState(const Window &window);
  ~LayerState();

  LayerState(const LayerState &) = delete;
  LayerState &operator=(const LayerState &) = delete;

  const Window *window; // Windowの破棄後はnullptr

  bool sortByY = false;
  std::vector<LayerItem> drawn; // 描画順
};

const std::vector<LayerState *> &allLayers(); // 作成順

// 画像と文で共通
std::uint64_t nextDrawSequence();

struct ImageToRender {
  const DrawnImageState *drawn;
  ImageLook look; // 補間後の値
};

struct ItemToRender {
  std::variant<ImageToRender, TextToRender> item;
  double bottom; // sortByYの比較値
  std::uint64_t sequence;
};

// 奥から手前の順
std::vector<ItemToRender> drawingOrder(const LayerState &layer, double alpha);

// 補間用の値の保存
void rememberLayerLooks();

void disconnectLayers(const Window *window); // Windowのデストラクタ用
} // namespace Teller::Internal
