#pragma once

#include <Teller/Graphics/Image.hpp>

#include <Graphics/DrawBus.hpp>
#include <Smooth/Transition.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace Teller::Internal {
struct ImageState;
struct LayerState;

// コピーしたImageと共有
using ImageFrames = std::vector<std::shared_ptr<ImageData>>;

// 補間対象の値
struct ImageLook {
  double x;
  double y;
  double scaleX;
  double scaleY;
  double rotation;
  double opacity;
};

// 描画中の画像1つ
struct DrawnImageState {
  DrawnImageState(const ImageState &owner, std::uint64_t sequence);

  // アドレスの登録あり
  DrawnImageState(const DrawnImageState &) = delete;
  DrawnImageState &operator=(const DrawnImageState &) = delete;

  const ImageState *owner; // Imageの移動後も不変

  std::shared_ptr<const ImageFrames> frames;
  std::uint64_t sequence; // 全レイヤー共通の描画順

  // 基準点の座標(画面中央が原点 上が正)
  double x = 0.0;
  double y = 0.0;

  // outBackの範囲外あり
  double scaleX = 100.0;
  double scaleY = 100.0;
  double rotation = 0.0;
  double opacity = 100.0;

  bool visible = true;
  bool flipX = false;
  bool flipY = false;
  Anchor anchor = Anchor::center;
  int frame = 0; // framesの添え字

  // 前の周期の値
  bool hasPrevious = false; // draw()した周期はfalse
  ImageLook previous{};

  // 宣言順の変更禁止(上の値を参照)
  Transition xTransition;
  Transition yTransition;
  Transition scaleXTransition;
  Transition scaleYTransition;
  Transition rotationTransition;
  Transition opacityTransition;
};

struct ImageState {
  ImageState(Layer &layer, std::shared_ptr<const ImageFrames> frames);
  ~ImageState();

  ImageState(const ImageState &) = delete;
  ImageState &operator=(const ImageState &) = delete;

  // 初回のdraw()まで参照禁止(初期化順対策)
  Layer *layer;
  bool layerResolved = false;
  std::weak_ptr<LayerState> layerState;

  std::shared_ptr<const ImageFrames> frames;

  // 次回描画分の値(宣言順の変更禁止)
  DrawnImageState base;

  std::map<int, std::unique_ptr<DrawnImageState>> drawn; // キーは番号

  int nextId = 0;
};

// 1コマのImageの作成
struct ImageAccess {
  [[nodiscard]] static Image make(Layer &layer,
                                  std::shared_ptr<ImageData> data) {
    auto frames = std::make_shared<ImageFrames>();
    frames->push_back(std::move(data));
    return Image(std::make_unique<ImageState>(layer, std::move(frames)));
  }
};

const ImageData &currentFrame(const DrawnImageState &drawn);

// 左上: 0 / 右下: 1
struct AnchorRatio {
  double x;
  double y;
};
AnchorRatio anchorRatio(Anchor anchor);

ImageLook currentLook(const DrawnImageState &drawn);

// 補間後の値
ImageLook lookAt(const DrawnImageState &drawn, double alpha);

// 回転前の大きさ
double scaledWidth(const DrawnImageState &drawn, const ImageLook &look);
double scaledHeight(const DrawnImageState &drawn, const ImageLook &look);
} // namespace Teller::Internal
