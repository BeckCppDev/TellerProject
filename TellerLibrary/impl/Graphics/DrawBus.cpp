#include <Graphics/DrawBus.hpp>
#include <Graphics/LayerState.hpp>
#include <Text/TextState.hpp>

#include <utility>
#include <vector>

namespace Teller::Internal {
namespace {
std::vector<DrawTarget *> &targets() {
  // 破棄順対策
  static auto *instance = new std::vector<DrawTarget *>;
  return *instance;
}
} // namespace

ImageData::ImageData(std::filesystem::path writtenPath,
                     std::filesystem::path sourceDirectory,
                     const EmbeddedAsset *embedded)
    : writtenPath(std::move(writtenPath)),
      sourceDirectory(std::move(sourceDirectory)), embedded(embedded) {}

ImageData::~ImageData() {
  // GPU上の画像の先行解放
  for (DrawTarget *target : targets()) {
    target->onImageReleased(this);
  }
  SDL_DestroySurface(surface);
}

void addDrawTarget(DrawTarget &target) { targets().push_back(&target); }

void removeDrawTarget(DrawTarget &target) { std::erase(targets(), &target); }

void deliverDraw(double alpha) {
  for (DrawTarget *target : targets()) {
    target->render(alpha);
  }
}

void rememberDrawn() {
  rememberLayerLooks();
  rememberTextLooks();
  for (DrawTarget *target : targets()) {
    target->rememberValues();
  }
}
} // namespace Teller::Internal
