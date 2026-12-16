#pragma once

#include <Teller/Asset/AssetEmbedding.hpp>

#include <SDL3/SDL.h>

#include <cmath>
#include <filesystem>

namespace Teller::Internal {
// メモリ上の画像(GPU上の画像はWindowごと)
struct ImageData {
  ImageData(std::filesystem::path writtenPath,
            std::filesystem::path sourceDirectory,
            const EmbeddedAsset *embedded);
  ~ImageData();

  ImageData(const ImageData &) = delete;
  ImageData &operator=(const ImageData &) = delete;

  std::filesystem::path writtenPath;     // 指定されたパス
  std::filesystem::path sourceDirectory; // writtenPathの記述元
  const EmbeddedAsset *embedded;         // 未埋め込みならnullptr
  SDL_Surface *surface = nullptr;        // 読み込み前はnullptr
  bool loadAttempted = false;
};

// 開いているWindow
class DrawTarget {
public:
  // alpha: 0は前の周期・1は現在
  virtual void render(double alpha) = 0;

  // 補間用の値の保存
  virtual void rememberValues() = 0;

  // ImageDataの破棄直前
  virtual void onImageReleased(const ImageData *image) = 0;

protected:
  ~DrawTarget() = default;
};

void addDrawTarget(DrawTarget &target);
void removeDrawTarget(DrawTarget &target);
void deliverDraw(double alpha);

// 全ての画像・文・Windowの補間用の値の保存
void rememberDrawn();

// alphaが1ならnowと完全一致
inline double interpolate(double previous, double now, double alpha) {
  return now - (now - previous) * (1.0 - alpha);
}

// 近い方向に回転
inline double interpolateAngle(double previous, double now, double alpha) {
  return now - std::remainder(now - previous, 360.0) * (1.0 - alpha);
}
} // namespace Teller::Internal
