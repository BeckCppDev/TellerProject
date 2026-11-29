#pragma once

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>

// LoopCtrl::update()がdeliverDraw()で、開いている全てのWindowに層を描かせる
// 描画の周期が処理の周期より速いときは、前の周期の値と今の値を補間して処理1回の間に何回か描く
namespace Teller::Internal
{
  // メモリ上の画像
  // GPU上の画像はWindowごとに持つ
  struct ImageData
  {
    ImageData(std::filesystem::path writtenPath, std::filesystem::path sourceDirectory);
    ~ImageData();

    ImageData(const ImageData&) = delete;
    ImageData& operator=(const ImageData&) = delete;

    // 利用者が書いたパスと、そのパスを書いたcppのフォルダ
    std::filesystem::path writtenPath;
    std::filesystem::path sourceDirectory;

    // 読み込むまではnullptr
    SDL_Surface* surface = nullptr;

    // 読み込みを試すのは1回だけ
    bool loadAttempted = false;
  };

  // 開いているWindow
  class DrawTarget
  {
  public:
    // 層を描いて画面に出す
    // alphaは0で前の処理の周期の値、1で今の値
    virtual void render(double alpha) = 0;

    // 処理の周期の終わりに、今の値を補間の前の値として覚える
    virtual void rememberValues() = 0;

    // ImageDataが消える直前に呼ばれる
    virtual void onImageReleased(const ImageData* image) = 0;

  protected:
    ~DrawTarget() = default;
  };

  void addDrawTarget(DrawTarget& target);
  void removeDrawTarget(DrawTarget& target);

  // LoopCtrl::update()だけが呼ぶ
  // alphaはDrawTarget::render()と同じ
  void deliverDraw(double alpha);

  // LoopCtrl::update()が処理の周期の終わりに呼ぶ
  // 開いていないWindowの層の画像も覚える
  void rememberDrawn();

  // alphaが1なら誤差なく今の値を返す
  inline double interpolate(double previous, double now, double alpha)
  {
    return now - (now - previous) * (1.0 - alpha);
  }

  // 近い向きに回る方へ補間する
  inline double interpolateAngle(double previous, double now, double alpha)
  {
    return now - std::remainder(now - previous, 360.0) * (1.0 - alpha);
  }

  // 作り直し前のFontが作る描く指示
  struct DrawMessage
  {
    std::shared_ptr<const ImageData> image;
    double x;
    double y;

    // 画像に掛ける0xRRGGBBの色で、白なら元の色のまま
    std::uint32_t tint = 0xFFFFFF;

    // 不透明度で、255なら元の濃さのまま
    std::uint8_t alpha = 255;
  };

  // 文字を層に描く仕組みがまだないので捨てる
  void publishDraw(DrawMessage message);
}
