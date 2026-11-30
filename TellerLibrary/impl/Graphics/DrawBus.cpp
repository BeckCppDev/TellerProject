#include <Graphics/DrawBus.hpp>
#include <Graphics/LayerState.hpp>
#include <Text/TextState.hpp>

#include <utility>
#include <vector>

namespace Teller::Internal
{
  namespace
  {
    // グローバルの画像とWindowのデストラクタから呼ばれるので、破棄順に左右されないよう解放しない
    std::vector<DrawTarget*>& targets()
    {
      static auto* instance = new std::vector<DrawTarget*>;
      return *instance;
    }
  }

  ImageData::ImageData(std::filesystem::path writtenPath, std::filesystem::path sourceDirectory)
    : writtenPath(std::move(writtenPath))
    , sourceDirectory(std::move(sourceDirectory))
  {
  }

  ImageData::~ImageData()
  {
    // 各WindowのGPU上の画像を先に消させる
    for (DrawTarget* target : targets())
    {
      target->onImageReleased(this);
    }
    SDL_DestroySurface(surface);
  }

  void addDrawTarget(DrawTarget& target)
  {
    targets().push_back(&target);
  }

  void removeDrawTarget(DrawTarget& target)
  {
    std::erase(targets(), &target);
  }

  void deliverDraw(double alpha)
  {
    for (DrawTarget* target : targets())
    {
      target->render(alpha);
    }
  }

  void rememberDrawn()
  {
    rememberLayerLooks();
    rememberTextLooks();
    for (DrawTarget* target : targets())
    {
      target->rememberValues();
    }
  }
}
