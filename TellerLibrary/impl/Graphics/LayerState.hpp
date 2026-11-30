#pragma once

#include <Teller/Graphics/Layer.hpp>

#include <Graphics/ImageState.hpp>
#include <Text/TextState.hpp>

#include <cstdint>
#include <variant>
#include <vector>

namespace Teller::Internal
{
  // 層に並べる、draw()で出したもの1つ
  // 画像と文を同じ一覧に並べ、重なる順を一緒に決める
  using LayerItem = std::variant<DrawnImageState*, DrawnTextState*>;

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
    std::vector<LayerItem> drawn;
  };

  // 作った順
  const std::vector<LayerState*>& allLayers();

  // 画像と文で通しの、draw()を呼んだ順の番号を返す
  std::uint64_t nextDrawSequence();

  // 描く画像と補間した値
  struct ImageToRender
  {
    const DrawnImageState* drawn;
    ImageLook look;
  };

  // 描くもの1つ
  struct ItemToRender
  {
    std::variant<ImageToRender, TextToRender> item;

    // Order::byYで比べる中央下の点のyで、補間した値から求める
    double bottom;

    std::uint64_t sequence;
  };

  // 奥から手前の順
  // Order::byYも補間した値で並べる
  // フォントや層が消えて描けない文は含めない
  std::vector<ItemToRender> drawingOrder(const LayerState& layer, double alpha);

  // 全ての層の画像の今の値を、補間の前の値として覚える
  // 文の値はrememberTextLooks()が覚える
  void rememberLayerLooks();

  // Windowが消える前に、つないだ全ての層を切り離す
  void disconnectLayers(const Window* window);
}
