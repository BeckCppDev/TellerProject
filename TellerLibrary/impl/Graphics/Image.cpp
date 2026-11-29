#include <Teller/Graphics/Image.hpp>
#include <Teller/Graphics/Layer.hpp>

#include <Asset/AssetFiles.hpp>
#include <Graphics/ImageState.hpp>
#include <Graphics/LayerState.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace Teller::Internal
{
  namespace
  {
    // draw()を呼んだ順の通し番号
    std::uint64_t drawSequence = 0;

    // 番号付きと番号なしのセッターで共有する
    struct SetterWarned
    {
      bool notFinite = false;
    };
    SetterWarned setXWarned;
    SetterWarned setYWarned;

    // warnedは呼び出し元の関数ごとに持たせる
    void warnInvalidId([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] int id, [[maybe_unused]] const char* result)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Image: %s() was given the number %d, which is not drawn now, so %s", function, id, result);
#endif
    }

    void warnNothingDrawn([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Image: %s() without a number does nothing because nothing is drawn", function);
#endif
    }

    void warnNotFinite([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] double value)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Image: %s() needs a finite number, but %g was given, so nothing is changed", function, value);
#endif
    }

    // PathはAssetPathかListedAssetPath
    template <class Path>
    std::shared_ptr<const ImageFrames> makeFrames(std::initializer_list<Path> paths)
    {
      auto frames = std::make_shared<ImageFrames>();
      for (const Path& path : paths)
      {
        // 実行ファイルの隣になければ、パスを書いたcppのフォルダから探す
        const std::filesystem::path sourceDirectory = toPath(path.location().file_name()).parent_path();
        frames->push_back(std::make_shared<ImageData>(toPath(path.path()), sourceDirectory));
      }
      return frames;
    }

    // 読めなかった最初のコマのパスを返し、全て読めたときは空を返す
    // ファイルを読むのはコマごとに1回だけ
    std::string loadFrames(const ImageFrames& frames)
    {
      std::string failedPath;
      for (const std::shared_ptr<ImageData>& frame : frames)
      {
        if (frame->surface == nullptr && !frame->loadAttempted)
        {
          frame->loadAttempted = true;
          const std::string resolved = resolveAssetPath(frame->writtenPath, frame->sourceDirectory);
          frame->surface = SDL_LoadPNG(resolved.c_str());
          if (frame->surface == nullptr && failedPath.empty())
          {
            failedPath = resolved;
          }
        }
        else if (frame->surface == nullptr && failedPath.empty())
        {
          failedPath = toUtf8(frame->writtenPath);
        }
      }
      return failedPath;
    }

    Transition::Handlers positionHandlers(double& position)
    {
      return {
        .read = [&position]
        {
          return position;
        },
        .apply = [&position](double value)
        {
          position = value;
        },
        .canSmooth = []
        {
          return true;
        },
      };
    }

    DrawnImageState* findDrawn(ImageState& state, int id)
    {
      const auto found = state.drawn.find(id);
      return found == state.drawn.end() ? nullptr : found->second.get();
    }

    std::vector<Transition*> collectTransitions(ImageState& state, Transition DrawnImageState::* member)
    {
      std::vector<Transition*> transitions;
      transitions.reserve(state.drawn.size());
      for (const auto& [id, drawn] : state.drawn)
      {
        transitions.push_back(&((*drawn).*member));
      }
      return transitions;
    }

    void eraseOne(ImageState& state, std::map<int, std::unique_ptr<DrawnImageState>>::iterator found)
    {
      if (const std::shared_ptr<LayerState> layer = state.layerState.lock())
      {
        std::erase(layer->drawn, found->second.get());
      }
      state.drawn.erase(found);
    }

    void eraseAll(ImageState& state)
    {
      if (const std::shared_ptr<LayerState> layer = state.layerState.lock())
      {
        std::erase_if(layer->drawn, [&state](const DrawnImageState* drawn)
        {
          return drawn->owner == &state;
        });
      }
      state.drawn.clear();
    }

    Change noChange()
    {
      return Change(std::vector<Transition*>{}, 0.0);
    }
  }

  DrawnImageState::DrawnImageState(const ImageState& owner, std::uint64_t sequence)
    : owner(&owner)
    , frames(owner.frames)
    , sequence(sequence)
    , xTransition(positionHandlers(x))
    , yTransition(positionHandlers(y))
  {
  }

  ImageState::ImageState(Layer& layer, std::shared_ptr<const ImageFrames> frames)
    : layer(&layer)
    , frames(std::move(frames))
  {
  }

  ImageState::~ImageState()
  {
    eraseAll(*this);
  }

  const ImageData& currentFrame(const DrawnImageState& drawn)
  {
    return *drawn.frames->front();
  }
}

namespace Teller
{
  DrawnImage::DrawnImage(Internal::ImageState* state, int id) noexcept
    : state_(state)
    , id_(id)
  {
  }

  void DrawnImage::erase()
  {
    const auto found = state_->drawn.find(id_);
    if (found == state_->drawn.end())
    {
      static bool warned = false;
      Internal::warnInvalidId(warned, "erase", id_, "nothing is changed");
      return;
    }
    Internal::eraseOne(*state_, found);
  }

  double DrawnImage::getX() const
  {
    const Internal::DrawnImageState* drawn = Internal::findDrawn(*state_, id_);
    if (drawn == nullptr)
    {
      static bool warned = false;
      Internal::warnInvalidId(warned, "getX", id_, "0 is returned");
      return 0.0;
    }
    return drawn->x;
  }

  double DrawnImage::getY() const
  {
    const Internal::DrawnImageState* drawn = Internal::findDrawn(*state_, id_);
    if (drawn == nullptr)
    {
      static bool warned = false;
      Internal::warnInvalidId(warned, "getY", id_, "0 is returned");
      return 0.0;
    }
    return drawn->y;
  }

  Change DrawnImage::setX(Pixels x)
  {
    Internal::DrawnImageState* drawn = Internal::findDrawn(*state_, id_);
    if (drawn == nullptr)
    {
      static bool warned = false;
      Internal::warnInvalidId(warned, "setX", id_, "nothing is changed");
      return Internal::noChange();
    }
    if (!std::isfinite(x.value()))
    {
      Internal::warnNotFinite(Internal::setXWarned.notFinite, "setX", x.value());
      return Internal::noChange();
    }
    return Change(drawn->xTransition, x.value());
  }

  Change DrawnImage::setY(Pixels y)
  {
    Internal::DrawnImageState* drawn = Internal::findDrawn(*state_, id_);
    if (drawn == nullptr)
    {
      static bool warned = false;
      Internal::warnInvalidId(warned, "setY", id_, "nothing is changed");
      return Internal::noChange();
    }
    if (!std::isfinite(y.value()))
    {
      Internal::warnNotFinite(Internal::setYWarned.notFinite, "setY", y.value());
      return Internal::noChange();
    }
    return Change(drawn->yTransition, y.value());
  }

  // グローバル変数の初期化から呼ばれるので、層の中身とファイルには触れない
  Image::Image(Layer& layer, AssetPath path)
    : state_(std::make_unique<Internal::ImageState>(layer, Internal::makeFrames({ path })))
  {
  }

  Image::Image(Layer& layer, std::initializer_list<ListedAssetPath> paths)
    : state_(std::make_unique<Internal::ImageState>(layer, Internal::makeFrames(paths)))
  {
  }

  Image::~Image() = default;

  // 読み込んだ画像はコピー元と共有する
  Image::Image(const Image& other)
    : state_(std::make_unique<Internal::ImageState>(*other.state_->layer, other.state_->frames))
  {
    state_->layerResolved = other.state_->layerResolved;
    state_->layerState = other.state_->layerState;
  }

  Image& Image::operator=(const Image& other)
  {
    if (this == &other)
    {
      return *this;
    }

    // std::vectorなどは、移動した後の元の変数にも代入する
    if (state_ == nullptr)
    {
      state_ = std::make_unique<Internal::ImageState>(*other.state_->layer, other.state_->frames);
    }
    else
    {
      Internal::eraseAll(*state_);
      state_->layer = other.state_->layer;
      state_->frames = other.state_->frames;
    }
    state_->layerResolved = other.state_->layerResolved;
    state_->layerState = other.state_->layerState;
    return *this;
  }

  // 出したものはヒープ上にあるので、層の一覧は書き換えなくてよい
  Image::Image(Image&& other) noexcept = default;

  Image& Image::operator=(Image&& other) noexcept
  {
    if (this == &other)
    {
      return *this;
    }

    // 代入される側が使った番号を、移した後に使い回さない
    const int nextId = state_ == nullptr ? 0 : state_->nextId;

    // 古い状態は出しているものごと消える
    state_ = std::move(other.state_);
    if (state_ != nullptr)
    {
      state_->nextId = (std::max)(state_->nextId, nextId);
    }
    return *this;
  }

  int Image::draw()
  {
    Internal::ImageState& state = *state_;

    if (!state.layerResolved)
    {
      state.layerResolved = true;
      state.layerState = state.layer->state_;
    }
    const std::shared_ptr<Internal::LayerState> layer = state.layerState.lock();
    if (layer == nullptr)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Image: draw() failed because its Layer was destroyed");
      }
#endif
      return -1;
    }

    if (state.frames->empty())
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Image: draw() failed because no file was given");
      }
#endif
      return -1;
    }

    const std::string failedPath = Internal::loadFrames(*state.frames);
    if (!failedPath.empty())
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Image: draw() failed to load %s: %s", failedPath.c_str(), SDL_GetError());
      }
#endif
      return -1;
    }

    auto drawn = std::make_unique<Internal::DrawnImageState>(state, Internal::drawSequence++);
    layer->drawn.push_back(drawn.get());
    const int id = state.nextId++;
    state.drawn.emplace(id, std::move(drawn));
    return id;
  }

  void Image::erase()
  {
    Internal::eraseAll(*state_);
  }

  Change Image::setX(Pixels x)
  {
    if (!std::isfinite(x.value()))
    {
      Internal::warnNotFinite(Internal::setXWarned.notFinite, "setX", x.value());
      return Internal::noChange();
    }
    if (state_->drawn.empty())
    {
      static bool warned = false;
      Internal::warnNothingDrawn(warned, "setX");
      return Internal::noChange();
    }
    return Change(Internal::collectTransitions(*state_, &Internal::DrawnImageState::xTransition), x.value());
  }

  Change Image::setY(Pixels y)
  {
    if (!std::isfinite(y.value()))
    {
      Internal::warnNotFinite(Internal::setYWarned.notFinite, "setY", y.value());
      return Internal::noChange();
    }
    if (state_->drawn.empty())
    {
      static bool warned = false;
      Internal::warnNothingDrawn(warned, "setY");
      return Internal::noChange();
    }
    return Change(Internal::collectTransitions(*state_, &Internal::DrawnImageState::yTransition), y.value());
  }

  DrawnImage Image::operator[](int id)
  {
    return DrawnImage(state_.get(), id);
  }
}
