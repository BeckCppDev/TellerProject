#include <Window/WindowInternal.hpp>
#include <Input/InputBus.hpp>
#include <Loop/ClockInternal.hpp>
#include <Units/TruncatedPixels.hpp>

#include <cmath>

namespace Teller::Internal
{
  namespace
  {
    // SDL_WindowからWindowStateを引くためのプロパティ名
    constexpr const char* statePropertyName = "Teller.WindowState";

    constexpr const char* defaultTitle = "No name? How avant-garde! I'll call it \"Untitled\" for now.";

    // 本家と同じ解像度
    constexpr int defaultWidth = 640;
    constexpr int defaultHeight = 480;

    // 配布後の原因調査のためReleaseでも出す
    void logError(const char* what)
    {
      SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s failed: %s", what, SDL_GetError());
    }

    // warnedは呼び出し元の関数ごとに持たせる
    void warnNotPositive([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] double value)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s() needs a size greater than 0, but %g was given, so nothing is changed", function, value);
#endif
    }

    void warnIgnoredInExpand([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s() does nothing while the resize mode is expand", function);
#endif
    }

    // SDL3の中で参照カウントされるので、Windowごとに呼んでよい
    bool ensureVideo(WindowState& state)
    {
      if (state.videoInitialized)
      {
        return true;
      }
      if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
      {
        logError("SDL_InitSubSystem");
        return false;
      }
      state.videoInitialized = true;
      return true;
    }

    // SDL3の座標のままの値
    struct OsWindowState
    {
      int x = 0;
      int y = 0;
      int width = 0;
      int height = 0;
    };

    // OSから来る値は全てこの2つを通す
    // TASの再生時に記録した値へ差し替える箇所
    OsWindowState readOsWindowState(SDL_Window* handle)
    {
      OsWindowState result;
      SDL_GetWindowPosition(handle, &result.x, &result.y);
      SDL_GetWindowSize(handle, &result.width, &result.height);
      return result;
    }

    // 映像の機能を準備してから呼ぶ
    SDL_Rect readMainDisplayBounds()
    {
      SDL_Rect bounds{};
      if (!SDL_GetDisplayBounds(SDL_GetPrimaryDisplay(), &bounds))
      {
        logError("SDL_GetDisplayBounds");
      }
      return bounds;
    }

    // SDL3の座標はデスクトップの左上が0で、yは下が正、ウインドウの左上を指す
    // 往復しても値がずれないよう、半分の長さは同じ切り捨ての式で求める
    struct DesktopOrigin
    {
      // メインのディスプレイの中央の、SDL3の座標
      int x = 0;
      int y = 0;
    };

    DesktopOrigin readDesktopOrigin()
    {
      const SDL_Rect bounds = readMainDisplayBounds();
      return { bounds.x + bounds.w / 2, bounds.y + bounds.h / 2 };
    }

    int toTellerX(int sdlX, int width, const DesktopOrigin& origin)
    {
      return sdlX + width / 2 - origin.x;
    }

    int toTellerY(int sdlY, int height, const DesktopOrigin& origin)
    {
      return origin.y - (sdlY + height / 2);
    }

    int toSdlX(int tellerX, int width, const DesktopOrigin& origin)
    {
      return origin.x + tellerX - width / 2;
    }

    int toSdlY(int tellerY, int height, const DesktopOrigin& origin)
    {
      return origin.y - tellerY - height / 2;
    }

    // 開いているときだけ呼ぶ
    int readWidth(const WindowState& state)
    {
      return readOsWindowState(state.handle).width;
    }

    int readHeight(const WindowState& state)
    {
      return readOsWindowState(state.handle).height;
    }

    int readX(const WindowState& state)
    {
      const OsWindowState now = readOsWindowState(state.handle);
      return toTellerX(now.x, now.width, readDesktopOrigin());
    }

    int readY(const WindowState& state)
    {
      const OsWindowState now = readOsWindowState(state.handle);
      return toTellerY(now.y, now.height, readDesktopOrigin());
    }

    int readScreenWidth(const WindowState& state)
    {
      return state.gameWidth;
    }

    int readScreenHeight(const WindowState& state)
    {
      return state.gameHeight;
    }

    void applyFullscreen(WindowState& state)
    {
      if (state.settings.fullscreen == FullscreenMode::windowed)
      {
        if (!SDL_SetWindowFullscreen(state.handle, false))
        {
          logError("SDL_SetWindowFullscreen");
        }
        return;
      }

      // nullptrはディスプレイの解像度を変えない全画面
      if (!SDL_SetWindowFullscreenMode(state.handle, nullptr))
      {
        logError("SDL_SetWindowFullscreenMode");
        return;
      }

      if (!SDL_SetWindowFullscreen(state.handle, true))
      {
        logError("SDL_SetWindowFullscreen");
      }
    }

    void applyResizeMode(WindowState& state)
    {
      if (state.renderer == nullptr)
      {
        return;
      }

      if (state.settings.resizeMode == Resize::scale)
      {
        // ゲーム画面の座標のまま描くと、SDL3が拡大と黒い帯の処理を行う
        // ドット絵の点をそろえるため整数倍に限る
        // ゲーム画面より小さいウインドウでは1倍のまま端が切れる
        if (!SDL_SetRenderLogicalPresentation(state.renderer, state.gameWidth, state.gameHeight, SDL_LOGICAL_PRESENTATION_INTEGER_SCALE))
        {
          logError("SDL_SetRenderLogicalPresentation");
        }
        return;
      }

      if (!SDL_SetRenderLogicalPresentation(state.renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED))
      {
        logError("SDL_SetRenderLogicalPresentation");
      }
    }

    void closeWindow(WindowState& state)
    {
      state.widthTransition.cancel();
      state.heightTransition.cancel();
      state.xTransition.cancel();
      state.yTransition.cancel();
      state.screenWidthTransition.cancel();
      state.screenHeightTransition.cancel();

      removeDrawListener(state);

      // 閉じた後に届く通知はウインドウを特定できず捨てるので、ここで離したことにする
      releaseWindowKeys(state.owner);

      if (state.renderer != nullptr)
      {
        SDL_DestroyRenderer(state.renderer);
        state.renderer = nullptr;
      }

      SDL_DestroyWindow(state.handle);
      state.handle = nullptr;
    }

    // SDL3は大きさを変えても左上を保つので、位置を決め直して中心を保つ
    void applyWidth(WindowState& state, int px)
    {
      state.settings.width = px;
      if (state.handle == nullptr)
      {
        return;
      }
      const DesktopOrigin origin = readDesktopOrigin();
      const OsWindowState before = readOsWindowState(state.handle);
      const int centerX = toTellerX(before.x, before.width, origin);
      // もう一方の軸はプレイヤーが変えている可能性があるので実際の値を使う
      SDL_SetWindowSize(state.handle, px, before.height);
      // OSが大きさを直すことがあるので読み直す
      const OsWindowState after = readOsWindowState(state.handle);
      SDL_SetWindowPosition(state.handle, toSdlX(centerX, after.width, origin), after.y);
    }

    void applyHeight(WindowState& state, int px)
    {
      state.settings.height = px;
      if (state.handle == nullptr)
      {
        return;
      }
      const DesktopOrigin origin = readDesktopOrigin();
      const OsWindowState before = readOsWindowState(state.handle);
      const int centerY = toTellerY(before.y, before.height, origin);
      SDL_SetWindowSize(state.handle, before.width, px);
      const OsWindowState after = readOsWindowState(state.handle);
      SDL_SetWindowPosition(state.handle, after.x, toSdlY(centerY, after.height, origin));
    }

    void applyX(WindowState& state, int px)
    {
      state.settings.x = px;
      if (state.handle == nullptr)
      {
        return;
      }
      const OsWindowState now = readOsWindowState(state.handle);
      SDL_SetWindowPosition(state.handle, toSdlX(px, now.width, readDesktopOrigin()), now.y);
    }

    void applyY(WindowState& state, int px)
    {
      state.settings.y = px;
      if (state.handle == nullptr)
      {
        return;
      }
      const OsWindowState now = readOsWindowState(state.handle);
      SDL_SetWindowPosition(state.handle, now.x, toSdlY(px, now.height, readDesktopOrigin()));
    }

    void applyScreenWidth(WindowState& state, int px)
    {
      state.gameWidth = px;
      applyResizeMode(state);
    }

    void applyScreenHeight(WindowState& state, int px)
    {
      state.gameHeight = px;
      applyResizeMode(state);
    }

    // 警告は全てのセッターで合わせて1回だけ出す
    bool canSmooth(const WindowState& state)
    {
      if (state.handle != nullptr)
      {
        return true;
      }
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: smooth() before open() is applied at once");
      }
#endif
      return false;
    }

    Transition::Handlers makeHandlers(WindowState& state, int (*read)(const WindowState&), void (*apply)(WindowState&, int))
    {
      return {
        .read = [&state, read]
        {
          return static_cast<double>(read(state));
        },
        .apply = [&state, apply](double value)
        {
          apply(state, static_cast<int>(std::lround(value)));
        },
        .canSmooth = [&state]
        {
          return canSmooth(state);
        },
      };
    }

    WindowState* findState(SDL_WindowID id)
    {
      SDL_Window* handle = SDL_GetWindowFromID(id);
      if (handle == nullptr)
      {
        return nullptr;
      }
      return static_cast<WindowState*>(SDL_GetPointerProperty(SDL_GetWindowProperties(handle), statePropertyName, nullptr));
    }
  }

  WindowState::WindowState()
    : widthTransition(makeHandlers(*this, readWidth, applyWidth))
    , heightTransition(makeHandlers(*this, readHeight, applyHeight))
    , xTransition(makeHandlers(*this, readX, applyX))
    , yTransition(makeHandlers(*this, readY, applyY))
    , screenWidthTransition(makeHandlers(*this, readScreenWidth, applyScreenWidth))
    , screenHeightTransition(makeHandlers(*this, readScreenHeight, applyScreenHeight))
    , ignoredTransition({
        .read = []
        {
          return 0.0;
        },
        .apply = [](double)
        {
        },
        .canSmooth = []
        {
          return false;
        },
      })
  {
  }

  void WindowState::onFrame(std::span<const DrawMessage>)
  {
    if (renderer == nullptr)
    {
      return;
    }

    // 黒い帯の部分も含めて塗る
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
    SDL_RenderClear(renderer);

    // expandは見える範囲が変わるので、今の大きさを使う
    int screenWidth = gameWidth;
    int screenHeight = gameHeight;
    if (settings.resizeMode == Resize::expand)
    {
      SDL_GetCurrentRenderOutputSize(renderer, &screenWidth, &screenHeight);
    }

    const Color& background = settings.backgroundColor;
    SDL_SetRenderDrawColor(renderer, background.r(), background.g(), background.b(), SDL_ALPHA_OPAQUE);
    const SDL_FRect screen{ 0.0f, 0.0f, static_cast<float>(screenWidth), static_cast<float>(screenHeight) };
    SDL_RenderFillRect(renderer, &screen);

    SDL_RenderPresent(renderer);
  }

  void WindowState::onImageReleased(const ImageData*)
  {
  }

  void WindowState::onSourceReleased(const void*)
  {
  }

  void processEvents()
  {
    // open()の前は受け取る通知がない
    if (SDL_WasInit(SDL_INIT_EVENTS) == 0)
    {
      return;
    }

    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
      switch (event.type)
      {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        {
          if (WindowState* state = findState(event.window.windowID))
          {
            closeWindow(*state);
            if (state->settings.closeBehavior == CloseBehavior::quit)
            {
              requestQuit();
            }
          }
          break;
        }
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
        {
          if (event.key.repeat)
          {
            break;
          }
          WindowState* state = findState(event.key.windowID);
          if (state == nullptr)
          {
            break;
          }
          receiveKey(state->owner, event.key.scancode, event.key.down);
          break;
        }
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        {
          // SDL3はSDLのウインドウ間でフォーカスが移っても離した通知を送らず、後の離した通知は移った先のウインドウIDで届く
          // そのためフォーカスを失った時点で離したことにする
          if (WindowState* state = findState(event.window.windowID))
          {
            releaseWindowKeys(state->owner);
          }
          break;
        }
        default:
        {
          break;
        }
      }
    }
  }
}

namespace Teller
{
  Window::Window()
    : Window(Internal::defaultTitle)
  {
  }

  Window::Window(std::string_view title)
    : Window(title, Internal::defaultWidth, Internal::defaultHeight)
  {
  }

  // グローバル変数の初期化から呼ばれるので、SDL3は準備なしで使えるログの他には触れない
  Window::Window(std::string_view title, Pixels width, Pixels height)
    : state_(std::make_unique<Internal::WindowState>())
  {
    int widthPx = Internal::truncatedPx(width);
    int heightPx = Internal::truncatedPx(height);
    if (widthPx <= 0 || heightPx <= 0)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: the width and height must be greater than 0, but %g x %g was given, so %d x %d is used", width.value(), height.value(), Internal::defaultWidth, Internal::defaultHeight);
      }
#endif
      widthPx = Internal::defaultWidth;
      heightPx = Internal::defaultHeight;
    }

    Internal::WindowSettings& settings = state_->settings;
    settings.title = title;
    settings.width = widthPx;
    settings.height = heightPx;
    state_->gameWidth = widthPx;
    state_->gameHeight = heightPx;
    state_->owner = this;
  }

  Window::~Window()
  {
    if (state_->handle != nullptr)
    {
      Internal::closeWindow(*state_);
    }
    Internal::releaseInputSubscriptions(this);
    if (state_->videoInitialized)
    {
      SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
  }

  void Window::open()
  {
    if (state_->handle != nullptr)
    {
      return;
    }

    // 通知を処理するLoopCtrlがないとウインドウが固まる
    Internal::requireLoopCtrl("Teller::Window: open()");

    const Internal::WindowSettings& settings = state_->settings;

    if (!Internal::ensureVideo(*state_))
    {
      return;
    }

    const Internal::DesktopOrigin origin = Internal::readDesktopOrigin();

    // 設定途中の姿を見せないよう、隠した状態で作って最後に表示する
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, settings.title.c_str());
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, settings.width);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, settings.height);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, Internal::toSdlX(settings.x, settings.width, origin));
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, Internal::toSdlY(settings.y, settings.height, origin));
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, settings.resizable);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_BORDERLESS_BOOLEAN, !settings.bordered);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_ALWAYS_ON_TOP_BOOLEAN, settings.alwaysOnTop);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, true);
    state_->handle = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);

    if (state_->handle == nullptr)
    {
      Internal::logError("SDL_CreateWindowWithProperties");
      return;
    }

    SDL_SetPointerProperty(SDL_GetWindowProperties(state_->handle), Internal::statePropertyName, state_.get());

    state_->renderer = SDL_CreateRenderer(state_->handle, nullptr);
    if (state_->renderer == nullptr)
    {
      Internal::logError("SDL_CreateRenderer");
    }
    Internal::applyResizeMode(*state_);
    Internal::addDrawListener(*state_);

    if (settings.fullscreen != FullscreenMode::windowed)
    {
      Internal::applyFullscreen(*state_);
    }

    SDL_ShowWindow(state_->handle);
  }

  void Window::close()
  {
    if (state_->handle == nullptr)
    {
      return;
    }
    // 再びopen()できるようSDL_QuitSubSystemはデストラクタで行う
    Internal::closeWindow(*state_);
  }

  bool Window::isOpen() const
  {
    return state_->handle != nullptr;
  }

  std::string Window::getTitle() const
  {
    return state_->settings.title;
  }

  void Window::setTitle(std::string_view title)
  {
    state_->settings.title = title;
    if (state_->handle != nullptr)
    {
      SDL_SetWindowTitle(state_->handle, state_->settings.title.c_str());
    }
  }

  int Window::getWidth() const
  {
    if (state_->handle == nullptr)
    {
      return state_->settings.width;
    }
    return Internal::readWidth(*state_);
  }

  int Window::getHeight() const
  {
    if (state_->handle == nullptr)
    {
      return state_->settings.height;
    }
    return Internal::readHeight(*state_);
  }

  Change Window::setWidth(Pixels width)
  {
    const int px = Internal::truncatedPx(width);
    if (px <= 0)
    {
      static bool warned = false;
      Internal::warnNotPositive(warned, "setWidth", width.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->widthTransition, px);
  }

  Change Window::setHeight(Pixels height)
  {
    const int px = Internal::truncatedPx(height);
    if (px <= 0)
    {
      static bool warned = false;
      Internal::warnNotPositive(warned, "setHeight", height.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->heightTransition, px);
  }

  int Window::getScreenWidth() const
  {
    if (state_->settings.resizeMode == Resize::scale)
    {
      return state_->gameWidth;
    }
    // 開く前でもディスプレイの大きさを読めるようにする
    if (!Internal::ensureVideo(*state_))
    {
      return 0;
    }
    return Internal::readMainDisplayBounds().w;
  }

  int Window::getScreenHeight() const
  {
    if (state_->settings.resizeMode == Resize::scale)
    {
      return state_->gameHeight;
    }
    if (!Internal::ensureVideo(*state_))
    {
      return 0;
    }
    return Internal::readMainDisplayBounds().h;
  }

  Change Window::setScreenWidth(Pixels width)
  {
    if (state_->settings.resizeMode == Resize::expand)
    {
      static bool warned = false;
      Internal::warnIgnoredInExpand(warned, "setScreenWidth");
      return Change(state_->ignoredTransition, 0.0);
    }
    const int px = Internal::truncatedPx(width);
    if (px <= 0)
    {
      static bool warned = false;
      Internal::warnNotPositive(warned, "setScreenWidth", width.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->screenWidthTransition, px);
  }

  Change Window::setScreenHeight(Pixels height)
  {
    if (state_->settings.resizeMode == Resize::expand)
    {
      static bool warned = false;
      Internal::warnIgnoredInExpand(warned, "setScreenHeight");
      return Change(state_->ignoredTransition, 0.0);
    }
    const int px = Internal::truncatedPx(height);
    if (px <= 0)
    {
      static bool warned = false;
      Internal::warnNotPositive(warned, "setScreenHeight", height.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->screenHeightTransition, px);
  }

  int Window::getX() const
  {
    if (state_->handle == nullptr)
    {
      return state_->settings.x;
    }
    return Internal::readX(*state_);
  }

  int Window::getY() const
  {
    if (state_->handle == nullptr)
    {
      return state_->settings.y;
    }
    return Internal::readY(*state_);
  }

  Change Window::setX(Pixels x)
  {
    return Change(state_->xTransition, Internal::truncatedPx(x));
  }

  Change Window::setY(Pixels y)
  {
    return Change(state_->yTransition, Internal::truncatedPx(y));
  }

  bool Window::isResizable() const
  {
    return state_->settings.resizable;
  }

  void Window::setResizable(bool resizable)
  {
    state_->settings.resizable = resizable;
    if (state_->handle != nullptr && !SDL_SetWindowResizable(state_->handle, resizable))
    {
      Internal::logError("SDL_SetWindowResizable");
    }
  }

  Resize Window::getResizeMode() const
  {
    return state_->settings.resizeMode;
  }

  void Window::setResizeMode(Resize mode)
  {
    state_->settings.resizeMode = mode;
    Internal::applyResizeMode(*state_);
  }

  bool Window::isBordered() const
  {
    return state_->settings.bordered;
  }

  void Window::setBordered(bool bordered)
  {
    state_->settings.bordered = bordered;
    if (state_->handle != nullptr && !SDL_SetWindowBordered(state_->handle, bordered))
    {
      Internal::logError("SDL_SetWindowBordered");
    }
  }

  FullscreenMode Window::getFullscreen() const
  {
    return state_->settings.fullscreen;
  }

  void Window::setFullscreen(FullscreenMode mode)
  {
    state_->settings.fullscreen = mode;
    if (state_->handle != nullptr)
    {
      Internal::applyFullscreen(*state_);
    }
  }

  bool Window::isAlwaysOnTop() const
  {
    return state_->settings.alwaysOnTop;
  }

  void Window::setAlwaysOnTop(bool alwaysOnTop)
  {
    state_->settings.alwaysOnTop = alwaysOnTop;
    if (state_->handle != nullptr && !SDL_SetWindowAlwaysOnTop(state_->handle, alwaysOnTop))
    {
      Internal::logError("SDL_SetWindowAlwaysOnTop");
    }
  }

  CloseBehavior Window::getCloseBehavior() const
  {
    return state_->settings.closeBehavior;
  }

  void Window::setCloseBehavior(CloseBehavior behavior)
  {
    state_->settings.closeBehavior = behavior;
  }
}
