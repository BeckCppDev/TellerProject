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

    // 画像の中心の位置で、画面の中央が0、yは上が正
    double x = 0.0;
    double y = 0.0;

    Transition xTransition;
    Transition yTransition;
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

    // キーはdraw()が返した番号
    std::map<int, std::unique_ptr<DrawnImageState>> drawn;

    int nextId = 0;
  };

  const ImageData& currentFrame(const DrawnImageState& drawn);
}
