#include <Teller/Graphics/Image.hpp>
#include <Teller/Graphics/Layer.hpp>

#include <Asset/AssetFiles.hpp>
#include <Graphics/ImageState.hpp>
#include <Graphics/LayerState.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>

namespace Teller::Internal
{
  namespace
  {
    // 番号付きと番号なしの同じ名前のセッターで共有し、理由ごとに1回だけ警告する
    struct SetterWarned
    {
      bool invalidId = false;
      bool notFinite = false;
      bool outOfRange = false;
    };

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

    // highestが無限大のときは、lowest以上の値を求める文にする
    void warnOutOfRange([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] double lowest, [[maybe_unused]] double highest, [[maybe_unused]] double value)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      if (std::isinf(highest))
      {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Image: %s() needs %g or more, but %g was given, so nothing is changed", function, lowest, value);
        return;
      }
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Image: %s() needs a value from %g to %g, but %g was given, so nothing is changed", function, lowest, highest, value);
#endif
    }

    void warnFrameOutOfRange([[maybe_unused]] bool& warned, [[maybe_unused]] int frame, [[maybe_unused]] int count)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Image: setFrame() was given the frame %d, but the image has %d frames, so the frame is not changed", frame, count);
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

    Transition::Handlers valueHandlers(double& value)
    {
      return {
        .read = [&value]
        {
          return value;
        },
        .apply = [&value](double applied)
        {
          value = applied;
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

    // これから出すものの値と、出ている全てのTransitionを集める
    std::vector<Transition*> collectTransitions(ImageState& state, Transition DrawnImageState::* member)
    {
      std::vector<Transition*> transitions;
      transitions.reserve(state.drawn.size() + 1);
      transitions.push_back(&(state.base.*member));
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
        std::erase(layer->drawn, LayerItem(found->second.get()));
      }
      state.drawn.erase(found);
    }

    void eraseAll(ImageState& state)
    {
      if (const std::shared_ptr<LayerState> layer = state.layerState.lock())
      {
        // 同じ層に並んでいる文は残す
        std::erase_if(layer->drawn, [&state](const LayerItem& item)
        {
          const DrawnImageState* const* image = std::get_if<DrawnImageState*>(&item);
          return image != nullptr && (*image)->owner == &state;
        });
      }
      state.drawn.clear();
    }

    Change noChange()
    {
      return Change(std::vector<Transition*>{}, 0.0);
    }

    // .smooth()を付けられるセッター
    struct RealSetter
    {
      const char* name;
      Transition DrawnImageState::* transition;

      // 両端を含む
      double lowest;
      double highest;

      SetterWarned warned;
    };

    constexpr double unbounded = std::numeric_limits<double>::infinity();
    RealSetter xSetter{ "setX", &DrawnImageState::xTransition, -unbounded, unbounded, {} };
    RealSetter ySetter{ "setY", &DrawnImageState::yTransition, -unbounded, unbounded, {} };
    RealSetter scaleXSetter{ "setScaleX", &DrawnImageState::scaleXTransition, 0.0, unbounded, {} };
    RealSetter scaleYSetter{ "setScaleY", &DrawnImageState::scaleYTransition, 0.0, unbounded, {} };
    RealSetter rotationSetter{ "setRotation", &DrawnImageState::rotationTransition, -unbounded, unbounded, {} };
    RealSetter opacitySetter{ "setOpacity", &DrawnImageState::opacityTransition, 0.0, 100.0, {} };

    // 使えない値は警告を出してfalseを返す
    bool acceptsValue(RealSetter& setter, double value)
    {
      if (!std::isfinite(value))
      {
        warnNotFinite(setter.warned.notFinite, setter.name, value);
        return false;
      }
      if (value < setter.lowest || value > setter.highest)
      {
        warnOutOfRange(setter.warned.outOfRange, setter.name, setter.lowest, setter.highest, value);
        return false;
      }
      return true;
    }

    // 番号を調べてから値を調べる
    Change changeOne(ImageState& state, int id, RealSetter& setter, double value)
    {
      DrawnImageState* drawn = findDrawn(state, id);
      if (drawn == nullptr)
      {
        warnInvalidId(setter.warned.invalidId, setter.name, id, "nothing is changed");
        return noChange();
      }
      if (!acceptsValue(setter, value))
      {
        return noChange();
      }
      return Change(drawn->*setter.transition, value);
    }

    // これから出すものの値と、出ている全てを変える
    Change changeAll(ImageState& state, RealSetter& setter, double value)
    {
      if (!acceptsValue(setter, value))
      {
        return noChange();
      }
      return Change(collectTransitions(state, setter.transition), value);
    }

    // 時間をかけずに変えるセッター
    template <class T>
    struct InstantSetter
    {
      const char* name;
      T DrawnImageState::* member;

      // 使えない値は警告を出してfalseを返す
      // nullptrなら全ての値を受け付ける
      bool (*accepts)(const ImageState& state, T value, SetterWarned& warned);

      SetterWarned warned;
    };

    // コマの数は、同じImageから出したもの全てで同じ
    bool acceptsFrame(const ImageState& state, int frame, SetterWarned& warned)
    {
      const int count = static_cast<int>(state.frames->size());
      if (frame >= 0 && frame < count)
      {
        return true;
      }
      warnFrameOutOfRange(warned.outOfRange, frame, count);
      return false;
    }

    InstantSetter<bool> visibleSetter{ "setVisible", &DrawnImageState::visible, nullptr, {} };
    InstantSetter<bool> flipXSetter{ "setFlipX", &DrawnImageState::flipX, nullptr, {} };
    InstantSetter<bool> flipYSetter{ "setFlipY", &DrawnImageState::flipY, nullptr, {} };
    InstantSetter<Anchor> anchorSetter{ "setAnchor", &DrawnImageState::anchor, nullptr, {} };
    InstantSetter<int> frameSetter{ "setFrame", &DrawnImageState::frame, acceptsFrame, {} };

    // 番号を調べてから値を調べる
    template <class T>
    void setOne(ImageState& state, int id, InstantSetter<T>& setter, T value)
    {
      DrawnImageState* drawn = findDrawn(state, id);
      if (drawn == nullptr)
      {
        warnInvalidId(setter.warned.invalidId, setter.name, id, "nothing is changed");
        return;
      }
      if (setter.accepts != nullptr && !setter.accepts(state, value, setter.warned))
      {
        return;
      }
      drawn->*setter.member = value;
    }

    // これから出すものの値と、出ている全てを変える
    template <class T>
    void setAll(ImageState& state, InstantSetter<T>& setter, T value)
    {
      if (setter.accepts != nullptr && !setter.accepts(state, value, setter.warned))
      {
        return;
      }
      state.base.*setter.member = value;
      for (const auto& [id, drawn] : state.drawn)
      {
        (*drawn).*setter.member = value;
      }
    }

    // fromが.smooth()で変わっている途中なら、toも同じ時刻に目標へ着く
    void copyLook(const DrawnImageState& from, DrawnImageState& to)
    {
      to.x = from.x;
      to.y = from.y;
      to.scaleX = from.scaleX;
      to.scaleY = from.scaleY;
      to.rotation = from.rotation;
      to.opacity = from.opacity;
      to.visible = from.visible;
      to.flipX = from.flipX;
      to.flipY = from.flipY;
      to.anchor = from.anchor;
      to.frame = from.frame;

      // follow()は値を写した後に呼ぶ
      to.xTransition.follow(from.xTransition);
      to.yTransition.follow(from.yTransition);
      to.scaleXTransition.follow(from.scaleXTransition);
      to.scaleYTransition.follow(from.scaleYTransition);
      to.rotationTransition.follow(from.rotationTransition);
      to.opacityTransition.follow(from.opacityTransition);
    }

    // 使えない番号は警告を出してnullptrを返す
    // warnedは呼び出し元の関数ごとに持たせ、resultは警告の文に入れる戻り値
    const DrawnImageState* findForGetter(ImageState& state, int id, bool& warned, const char* function, const char* result)
    {
      const DrawnImageState* drawn = findDrawn(state, id);
      if (drawn == nullptr)
      {
        warnInvalidId(warned, function, id, result);
      }
      return drawn;
    }
  }

  DrawnImageState::DrawnImageState(const ImageState& owner, std::uint64_t sequence)
    : owner(&owner)
    , frames(owner.frames)
    , sequence(sequence)
    , xTransition(valueHandlers(x))
    , yTransition(valueHandlers(y))
    , scaleXTransition(valueHandlers(scaleX))
    , scaleYTransition(valueHandlers(scaleY))
    , rotationTransition(valueHandlers(rotation))
    , opacityTransition(valueHandlers(opacity))
  {
  }

  ImageState::ImageState(Layer& layer, std::shared_ptr<const ImageFrames> frames)
    : layer(&layer)
    , frames(std::move(frames))
    , base(*this, 0)
  {
  }

  ImageState::~ImageState()
  {
    eraseAll(*this);
  }

  // frameはsetFrame()が範囲を調べてから入れる
  const ImageData& currentFrame(const DrawnImageState& drawn)
  {
    return *(*drawn.frames)[static_cast<std::size_t>(drawn.frame)];
  }

  AnchorRatio anchorRatio(Anchor anchor)
  {
    switch (anchor)
    {
      case Anchor::topLeft:
        return { 0.0, 0.0 };
      case Anchor::top:
        return { 0.5, 0.0 };
      case Anchor::topRight:
        return { 1.0, 0.0 };
      case Anchor::left:
        return { 0.0, 0.5 };
      case Anchor::right:
        return { 1.0, 0.5 };
      case Anchor::bottomLeft:
        return { 0.0, 1.0 };
      case Anchor::bottom:
        return { 0.5, 1.0 };
      case Anchor::bottomRight:
        return { 1.0, 1.0 };
      case Anchor::center:
      default:
        return { 0.5, 0.5 };
    }
  }

  ImageLook currentLook(const DrawnImageState& drawn)
  {
    return {
      .x = drawn.x,
      .y = drawn.y,
      .scaleX = drawn.scaleX,
      .scaleY = drawn.scaleY,
      .rotation = drawn.rotation,
      .opacity = drawn.opacity,
    };
  }

  ImageLook lookAt(const DrawnImageState& drawn, double alpha)
  {
    const ImageLook now = currentLook(drawn);
    if (!drawn.hasPrevious)
    {
      return now;
    }
    const ImageLook& previous = drawn.previous;
    return {
      .x = interpolate(previous.x, now.x, alpha),
      .y = interpolate(previous.y, now.y, alpha),
      .scaleX = interpolate(previous.scaleX, now.scaleX, alpha),
      .scaleY = interpolate(previous.scaleY, now.scaleY, alpha),
      .rotation = interpolateAngle(previous.rotation, now.rotation, alpha),
      .opacity = interpolate(previous.opacity, now.opacity, alpha),
    };
  }

  double scaledWidth(const DrawnImageState& drawn, const ImageLook& look)
  {
    return static_cast<double>(currentFrame(drawn).surface->w) * (std::max)(look.scaleX, 0.0) / 100.0;
  }

  double scaledHeight(const DrawnImageState& drawn, const ImageLook& look)
  {
    return static_cast<double>(currentFrame(drawn).surface->h) * (std::max)(look.scaleY, 0.0) / 100.0;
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
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getX", "0 is returned");
    return drawn == nullptr ? 0.0 : drawn->x;
  }

  double DrawnImage::getY() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getY", "0 is returned");
    return drawn == nullptr ? 0.0 : drawn->y;
  }

  Change DrawnImage::setX(Pixels x)
  {
    return Internal::changeOne(*state_, id_, Internal::xSetter, x.value());
  }

  Change DrawnImage::setY(Pixels y)
  {
    return Internal::changeOne(*state_, id_, Internal::ySetter, y.value());
  }

  double DrawnImage::getScaleX() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getScaleX", "0 is returned");
    return drawn == nullptr ? 0.0 : drawn->scaleX;
  }

  double DrawnImage::getScaleY() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getScaleY", "0 is returned");
    return drawn == nullptr ? 0.0 : drawn->scaleY;
  }

  Change DrawnImage::setScaleX(double percent)
  {
    return Internal::changeOne(*state_, id_, Internal::scaleXSetter, percent);
  }

  Change DrawnImage::setScaleY(double percent)
  {
    return Internal::changeOne(*state_, id_, Internal::scaleYSetter, percent);
  }

  double DrawnImage::getRotation() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getRotation", "0 is returned");
    return drawn == nullptr ? 0.0 : drawn->rotation;
  }

  Change DrawnImage::setRotation(Degrees angle)
  {
    return Internal::changeOne(*state_, id_, Internal::rotationSetter, angle.value());
  }

  double DrawnImage::getOpacity() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getOpacity", "0 is returned");
    return drawn == nullptr ? 0.0 : drawn->opacity;
  }

  Change DrawnImage::setOpacity(double percent)
  {
    return Internal::changeOne(*state_, id_, Internal::opacitySetter, percent);
  }

  bool DrawnImage::isVisible() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "isVisible", "false is returned");
    return drawn != nullptr && drawn->visible;
  }

  void DrawnImage::setVisible(bool visible)
  {
    Internal::setOne(*state_, id_, Internal::visibleSetter, visible);
  }

  bool DrawnImage::isFlipX() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "isFlipX", "false is returned");
    return drawn != nullptr && drawn->flipX;
  }

  bool DrawnImage::isFlipY() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "isFlipY", "false is returned");
    return drawn != nullptr && drawn->flipY;
  }

  void DrawnImage::setFlipX(bool flip)
  {
    Internal::setOne(*state_, id_, Internal::flipXSetter, flip);
  }

  void DrawnImage::setFlipY(bool flip)
  {
    Internal::setOne(*state_, id_, Internal::flipYSetter, flip);
  }

  Anchor DrawnImage::getAnchor() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getAnchor", "Anchor::center is returned");
    return drawn == nullptr ? Anchor::center : drawn->anchor;
  }

  void DrawnImage::setAnchor(Anchor anchor)
  {
    Internal::setOne(*state_, id_, Internal::anchorSetter, anchor);
  }

  int DrawnImage::getFrame() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getFrame", "0 is returned");
    return drawn == nullptr ? 0 : drawn->frame;
  }

  void DrawnImage::setFrame(int frame)
  {
    Internal::setOne(*state_, id_, Internal::frameSetter, frame);
  }

  bool DrawnImage::isDrawn() const
  {
    return state_->drawn.contains(id_);
  }

  int DrawnImage::getFrameCount() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getFrameCount", "0 is returned");
    return drawn == nullptr ? 0 : static_cast<int>(drawn->frames->size());
  }

  // draw()は全てのコマを読めたときだけ出すので、surfaceは必ずある
  int DrawnImage::getWidth() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getWidth", "0 is returned");
    return drawn == nullptr ? 0 : Internal::currentFrame(*drawn).surface->w;
  }

  int DrawnImage::getHeight() const
  {
    static bool warned = false;
    const Internal::DrawnImageState* drawn = Internal::findForGetter(*state_, id_, warned, "getHeight", "0 is returned");
    return drawn == nullptr ? 0 : Internal::currentFrame(*drawn).surface->h;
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
    Internal::copyLook(other.state_->base, state_->base);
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
      state_->base.frames = other.state_->frames;
    }
    state_->layerResolved = other.state_->layerResolved;
    state_->layerState = other.state_->layerState;
    Internal::copyLook(other.state_->base, state_->base);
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

    auto drawn = std::make_unique<Internal::DrawnImageState>(state, Internal::nextDrawSequence());
    Internal::copyLook(state.base, *drawn);
    layer->drawn.push_back(drawn.get());
    const int id = state.nextId++;
    state.drawn.emplace(id, std::move(drawn));
    return id;
  }

  void Image::erase()
  {
    Internal::eraseAll(*state_);
  }

  bool Image::isDrawn() const
  {
    return !state_->drawn.empty();
  }

  int Image::getNextId() const
  {
    return state_->nextId;
  }

  double Image::getX() const
  {
    return state_->base.x;
  }

  double Image::getY() const
  {
    return state_->base.y;
  }

  double Image::getScaleX() const
  {
    return state_->base.scaleX;
  }

  double Image::getScaleY() const
  {
    return state_->base.scaleY;
  }

  double Image::getRotation() const
  {
    return state_->base.rotation;
  }

  double Image::getOpacity() const
  {
    return state_->base.opacity;
  }

  bool Image::isVisible() const
  {
    return state_->base.visible;
  }

  bool Image::isFlipX() const
  {
    return state_->base.flipX;
  }

  bool Image::isFlipY() const
  {
    return state_->base.flipY;
  }

  Anchor Image::getAnchor() const
  {
    return state_->base.anchor;
  }

  int Image::getFrame() const
  {
    return state_->base.frame;
  }

  Change Image::setX(Pixels x)
  {
    return Internal::changeAll(*state_, Internal::xSetter, x.value());
  }

  Change Image::setY(Pixels y)
  {
    return Internal::changeAll(*state_, Internal::ySetter, y.value());
  }

  Change Image::setScaleX(double percent)
  {
    return Internal::changeAll(*state_, Internal::scaleXSetter, percent);
  }

  Change Image::setScaleY(double percent)
  {
    return Internal::changeAll(*state_, Internal::scaleYSetter, percent);
  }

  Change Image::setRotation(Degrees angle)
  {
    return Internal::changeAll(*state_, Internal::rotationSetter, angle.value());
  }

  Change Image::setOpacity(double percent)
  {
    return Internal::changeAll(*state_, Internal::opacitySetter, percent);
  }

  void Image::setVisible(bool visible)
  {
    Internal::setAll(*state_, Internal::visibleSetter, visible);
  }

  void Image::setFlipX(bool flip)
  {
    Internal::setAll(*state_, Internal::flipXSetter, flip);
  }

  void Image::setFlipY(bool flip)
  {
    Internal::setAll(*state_, Internal::flipYSetter, flip);
  }

  void Image::setAnchor(Anchor anchor)
  {
    Internal::setAll(*state_, Internal::anchorSetter, anchor);
  }

  void Image::setFrame(int frame)
  {
    Internal::setAll(*state_, Internal::frameSetter, frame);
  }

  DrawnImage Image::operator[](int id)
  {
    return DrawnImage(state_.get(), id);
  }
}
