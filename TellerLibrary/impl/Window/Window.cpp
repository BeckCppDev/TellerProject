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

    struct OsWindowState
    {
      int x = 0;
      int y = 0;
      int width = 0;
      int height = 0;
    };

    // OSから来る値は全てここを通す
    // TASの再生時に記録した値へ差し替える箇所
    OsWindowState readOsWindowState(SDL_Window* handle)
    {
      OsWindowState result;
      SDL_GetWindowPosition(handle, &result.x, &result.y);
      SDL_GetWindowSize(handle, &result.width, &result.height);
      return result;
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

    void applyWidth(WindowState& state, int px)
    {
      state.settings.width = px;
      if (state.handle != nullptr)
      {
        // もう一方の軸はユーザーが変えている可能性があるので実際の値を使う
        SDL_SetWindowSize(state.handle, px, readOsWindowState(state.handle).height);
      }
    }

    void applyHeight(WindowState& state, int px)
    {
      state.settings.height = px;
      if (state.handle != nullptr)
      {
        SDL_SetWindowSize(state.handle, readOsWindowState(state.handle).width, px);
      }
    }

    void applyX(WindowState& state, int px)
    {
      state.settings.x = px;
      if (state.handle != nullptr)
      {
        SDL_SetWindowPosition(state.handle, px, readOsWindowState(state.handle).y);
      }
    }

    void applyY(WindowState& state, int px)
    {
      state.settings.y = px;
      if (state.handle != nullptr)
      {
        SDL_SetWindowPosition(state.handle, readOsWindowState(state.handle).x, px);
      }
    }

    Transition::Handlers makeHandlers(WindowState& state, int OsWindowState::*axis, void (*apply)(WindowState&, int))
    {
      return {
        .read = [&state, axis]
        {
          return static_cast<double>(readOsWindowState(state.handle).*axis);
        },
        .apply = [&state, apply](double value)
        {
          apply(state, static_cast<int>(std::lround(value)));
        },
        .canSmooth = [&state]
        {
          return state.handle != nullptr;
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
    : widthTransition(makeHandlers(*this, &OsWindowState::width, applyWidth))
    , heightTransition(makeHandlers(*this, &OsWindowState::height, applyHeight))
    , xTransition(makeHandlers(*this, &OsWindowState::x, applyX))
    , yTransition(makeHandlers(*this, &OsWindowState::y, applyY))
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

  // グローバル変数の初期化から呼ばれるので、SDL3には触れない
  Window::Window(std::string_view title, Pixels width, Pixels height)
    : state_(std::make_unique<Internal::WindowState>())
  {
    Internal::WindowSettings& settings = state_->settings;
    settings.title = title;
    settings.width = Internal::truncatedPx(width);
    settings.height = Internal::truncatedPx(height);
    state_->gameWidth = settings.width;
    state_->gameHeight = settings.height;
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

    // SDL3の中で参照カウントされるので、Windowごとに呼んでよい
    if (!state_->videoInitialized)
    {
      if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
      {
        Internal::logError("SDL_InitSubSystem");
        return;
      }
      state_->videoInitialized = true;
    }

    const auto position = [](const std::optional<int>& value) -> Sint64
    {
      if (!value)
      {
        return SDL_WINDOWPOS_CENTERED;
      }
      return *value;
    };

    // 設定途中の姿を見せないよう、隠した状態で作って最後に表示する
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, settings.title.c_str());
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, settings.width);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, settings.height);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, position(settings.x));
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, position(settings.y));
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
    return Internal::readOsWindowState(state_->handle).width;
  }

  int Window::getHeight() const
  {
    if (state_->handle == nullptr)
    {
      return state_->settings.height;
    }
    return Internal::readOsWindowState(state_->handle).height;
  }

  Change Window::setWidth(Pixels width)
  {
    return Change(state_->widthTransition, Internal::truncatedPx(width));
  }

  Change Window::setHeight(Pixels height)
  {
    return Change(state_->heightTransition, Internal::truncatedPx(height));
  }

  int Window::getX() const
  {
    if (state_->handle == nullptr)
    {
      return state_->settings.x.value_or(0);
    }
    return Internal::readOsWindowState(state_->handle).x;
  }

  int Window::getY() const
  {
    if (state_->handle == nullptr)
    {
      return state_->settings.y.value_or(0);
    }
    return Internal::readOsWindowState(state_->handle).y;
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
