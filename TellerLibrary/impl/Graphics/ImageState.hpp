#pragma once

#include <Teller/Graphics/Image.hpp>

#include <Graphics/DrawBus.hpp>
#include <Smooth/Transition.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace Teller::Internal
{
  struct ImageState;
  struct LayerState;

  // コマの順に並べたファイル
  // コピーしたImageと共有する
  using ImageFrames = std::vector<std::shared_ptr<ImageData>>;

  // 描くときに補間する値
  struct ImageLook
  {
    double x;
    double y;
    double scaleX;
    double scaleY;
    double rotation;
    double opacity;
  };

  // draw()で出したもの1つ
  struct DrawnImageState
  {
    DrawnImageState(const ImageState& owner, std::uint64_t sequence);

    // Transitionがアドレスを登録するので、コピーと移動を禁止する
    DrawnImageState(const DrawnImageState&) = delete;
    DrawnImageState& operator=(const DrawnImageState&) = delete;

    // Imageを移動しても変わらない
    const ImageState* owner;

    std::shared_ptr<const ImageFrames> frames;

    // 全ての層で通しの、draw()を呼んだ順
    std::uint64_t sequence;

    // 寄せ方の点の位置で、画面の中央が0、yは上が正
    double x = 0.0;
    double y = 0.0;

    // Easing::outBackの途中では範囲の外に出ることがあり、描くときだけ範囲に収める
    double scaleX = 100.0;
    double scaleY = 100.0;
    double rotation = 0.0;
    double opacity = 100.0;

    bool visible = true;
    bool flipX = false;
    bool flipY = false;
    Anchor anchor = Anchor::center;

    // framesの添え字
    int frame = 0;

    // 前の処理の周期の終わりの値で、draw()した周期の間はない
    bool hasPrevious = false;
    ImageLook previous{};

    // 上の値を参照するので、値より後に並べる
    Transition xTransition;
    Transition yTransition;
    Transition scaleXTransition;
    Transition scaleYTransition;
    Transition rotationTransition;
    Transition opacityTransition;
  };

  struct ImageState
  {
    ImageState(Layer& layer, std::shared_ptr<const ImageFrames> frames);

    // 出しているものを層からも消す
    ~ImageState();

    ImageState(const ImageState&) = delete;
    ImageState& operator=(const ImageState&) = delete;

    // 別のcppのグローバル変数の層はまだ作られていないことがあるので、中身は最初のdraw()まで読まない
    Layer* layer;
    bool layerResolved = false;
    std::weak_ptr<LayerState> layerState;

    std::shared_ptr<const ImageFrames> frames;

    // これから出すものの値で、層には並べない
    // 作るときにframesを読むので、framesより後に並べる
    DrawnImageState base;

    // キーはdraw()が返した番号
    std::map<int, std::unique_ptr<DrawnImageState>> drawn;

    int nextId = 0;
  };

  const ImageData& currentFrame(const DrawnImageState& drawn);

  // 箱の左上を0、右下を1とした寄せ方の点の位置で、yは下が正
  struct AnchorRatio
  {
    double x;
    double y;
  };
  AnchorRatio anchorRatio(Anchor anchor);

  ImageLook currentLook(const DrawnImageState& drawn);

  // alphaはDrawTarget::render()と同じ
  ImageLook lookAt(const DrawnImageState& drawn, double alpha);

  // lookの拡大率での回す前の箱の大きさで、拡大率が0未満のときは0
  double scaledWidth(const DrawnImageState& drawn, const ImageLook& look);
  double scaledHeight(const DrawnImageState& drawn, const ImageLook& look);
}
