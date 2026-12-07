#include <Log/LogWindow.hpp>

// Logが動かないビルドではDear ImGuiを参照しない
#if TELLER_LOG_ENABLED

#include <Input/InputBus.hpp>
#include <Window/WindowInternal.hpp>

#include <imgui.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <vector>

namespace Teller::Internal
{
  namespace
  {
    constexpr int logGap = 16;

    // Dear ImGuiの行の高さの上限(IMGUI_FONT_SIZE_MAX)
    constexpr double maxLineHeight = 512.0;

    // 文字の絵をためる画像が足りなくなるとDear ImGuiがassertで止まるので、これより大きい文字は拡大して描く
    constexpr double maxGlyphHeight = 256.0;

    // 配布後の原因調査のためReleaseでも出す
    void logError(const char* what)
    {
      SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: %s failed: %s", what, SDL_GetError());
    }

    // つなぎ先が開いていれば右に、収まらなければ左に並べる
    // どちらにも収まらないときと、開いていないときはOSに任せる
    struct Placement
    {
      int x = SDL_WINDOWPOS_UNDEFINED;
      int y = SDL_WINDOWPOS_UNDEFINED;
    };

    Placement findPlacement(const LogState& state)
    {
      const int logWidth = state.settings.width;
      if (state.window == nullptr)
      {
        return {};
      }
      SDL_Window* game = WindowAccess::stateOf(*state.window).handle;
      if (game == nullptr)
      {
        return {};
      }

      int gameX = 0;
      int gameY = 0;
      int gameWidth = 0;
      int gameHeight = 0;
      SDL_Rect usable{};
      if (!SDL_GetWindowPosition(game, &gameX, &gameY) || !SDL_GetWindowSize(game, &gameWidth, &gameHeight) || !SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(game), &usable))
      {
        return {};
      }

      const int right = gameX + gameWidth + logGap;
      if (right + logWidth <= usable.x + usable.w)
      {
        return { right, gameY };
      }
      const int left = gameX - logGap - logWidth;
      if (left >= usable.x)
      {
        return { left, gameY };
      }
      return {};
    }

    // ゲームのウインドウのKeyboardにキーが届き続けるよう、フォーカスを奪わずに表示する
    void showWithoutFocus(SDL_Window* window)
    {
      // ヒントは全てのウインドウにかかるので戻す
      const char* current = SDL_GetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
      const std::string previous = current != nullptr ? current : "";
      SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
      SDL_ShowWindow(window);
      if (current != nullptr)
      {
        SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, previous.c_str());
      }
      else
      {
        SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
      }
    }

    // Dear ImGuiの関数は今の状態にかかるので、触る前に切り替える
    void useContext(const LogState& state)
    {
      ImGui::SetCurrentContext(state.imgui);
    }

    void forwardKey(LogState& state, const SDL_KeyboardEvent& key)
    {
      if (!state.forward || state.window == nullptr || key.repeat)
      {
        return;
      }

      std::erase(state.forwardedKeys, key.scancode);
      if (key.down)
      {
        state.forwardedKeys.push_back(key.scancode);
      }
      receiveKey(state.window, key.scancode, key.down, true);
    }
  }

  bool openLogWindow(LogState& state)
  {
    // SDL3の中で参照カウントされるので、Windowと別に呼んでよい
    if (!state.videoInitialized)
    {
      if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
      {
        logError("SDL_InitSubSystem");
        return false;
      }
      state.videoInitialized = true;
    }

    const Placement placement = findPlacement(state);

    // 設定途中の姿を見せないよう、隠した状態で作って最後に表示する
    const SDL_PropertiesID props = SDL_CreateProperties();
    const LogSettings& settings = state.settings;
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, settings.title.c_str());
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, settings.width);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, settings.height);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, placement.x);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, placement.y);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, settings.resizable);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_ALWAYS_ON_TOP_BOOLEAN, settings.alwaysOnTop);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, true);
    state.handle = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    if (state.handle == nullptr)
    {
      logError("SDL_CreateWindowWithProperties");
      return false;
    }

    state.renderer = SDL_CreateRenderer(state.handle, nullptr);
    if (state.renderer == nullptr)
    {
      logError("SDL_CreateRenderer");
      closeLogWindow(state);
      return false;
    }

    ImGuiContext* previous = ImGui::GetCurrentContext();
    state.imgui = ImGui::CreateContext();
    useContext(state);
    ImGuiIO& io = ImGui::GetIO();

    // ファイルに書き出させない
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    ImGui::StyleColorsDark();
    const bool rendererReady = ImGui_ImplSDLRenderer3_Init(state.renderer);
    ImGui::SetCurrentContext(previous);
    if (!rendererReady)
    {
      SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: ImGui_ImplSDLRenderer3_Init failed");
      closeLogWindow(state);
      return false;
    }
    applyLogFont(state);

    state.lastRenderNs = SDL_GetTicksNS();
    showWithoutFocus(state.handle);
    return true;
  }

  void closeLogWindow(LogState& state)
  {
    // 閉じた後は離した通知が届かない
    releaseForwardedKeys(state);

    if (state.imgui != nullptr)
    {
      ImGuiContext* previous = ImGui::GetCurrentContext();
      useContext(state);
      if (ImGui::GetIO().BackendRendererUserData != nullptr)
      {
        ImGui_ImplSDLRenderer3_Shutdown();
      }
      ImGui::DestroyContext(state.imgui);
      ImGui::SetCurrentContext(previous == state.imgui ? nullptr : previous);
      state.imgui = nullptr;
    }
    if (state.renderer != nullptr)
    {
      SDL_DestroyRenderer(state.renderer);
      state.renderer = nullptr;
    }
    if (state.handle != nullptr)
    {
      SDL_DestroyWindow(state.handle);
      state.handle = nullptr;
    }
  }

  void applyLogFont(LogState& state)
  {
    if (state.imgui == nullptr)
    {
      return;
    }
    ImGuiContext* previous = ImGui::GetCurrentContext();
    useContext(state);
    ImFontAtlas& fonts = *ImGui::GetIO().Fonts;
    ImFont* oldFont = fonts.Fonts.empty() ? nullptr : fonts.Fonts[0];

    // Dear ImGuiの大きさは行の高さで、整数に丸められる
    // 切り上げた分はExtraSizeScaleで戻す
    const double exactHeight = state.textSize * state.fontHeightRatio;
    const double lineHeight = std::min(std::ceil(exactHeight), maxLineHeight);
    ImFontConfig config;
    config.SizePixels = static_cast<float>(lineHeight);
    config.ExtraSizeScale = static_cast<float>(exactHeight / lineHeight);
    config.RasterizerDensity = static_cast<float>(std::min(1.0, maxGlyphHeight / exactHeight));

    if (!state.fontBytes.empty())
    {
      config.FontDataOwnedByAtlas = false;
      fonts.AddFontFromMemoryTTF(state.fontBytes.data(), static_cast<int>(state.fontBytes.size()), config.SizePixels, &config);
    }
    else
    {
      // ドット絵のフォントは13以外ではにじむ
      config.PixelSnapH = true;
      if (state.textSize == builtInTextSize)
      {
        fonts.AddFontDefaultBitmap(&config);
      }
      else
      {
        fonts.AddFontDefaultVector(&config);
      }
    }

    // 先頭のフォントが使われるので、足した後に古いフォントを消す
    if (oldFont != nullptr)
    {
      fonts.RemoveFont(oldFont);
    }
    ImGui::GetStyle().FontSizeBase = config.SizePixels;
    ImGui::SetCurrentContext(previous);
  }

  void releaseForwardedKeys(LogState& state)
  {
    if (state.window != nullptr)
    {
      for (const SDL_Scancode scancode : state.forwardedKeys)
      {
        receiveKey(state.window, scancode, false, true);
      }
    }
    state.forwardedKeys.clear();
  }

  void handleLogWindowEvent(LogState& state, const SDL_Event& event)
  {
    if (state.imgui == nullptr)
    {
      return;
    }
    useContext(state);
    ImGuiIO& io = ImGui::GetIO();
    switch (event.type)
    {
      case SDL_EVENT_MOUSE_MOTION:
      {
        io.AddMousePosEvent(event.motion.x, event.motion.y);
        break;
      }
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
      case SDL_EVENT_MOUSE_BUTTON_UP:
      {
        int button = -1;
        switch (event.button.button)
        {
          case SDL_BUTTON_LEFT:
          {
            button = 0;
            break;
          }
          case SDL_BUTTON_RIGHT:
          {
            button = 1;
            break;
          }
          case SDL_BUTTON_MIDDLE:
          {
            button = 2;
            break;
          }
          default:
          {
            break;
          }
        }
        if (button >= 0)
        {
          io.AddMouseButtonEvent(button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        }
        break;
      }
      case SDL_EVENT_MOUSE_WHEEL:
      {
        // 横の向きはSDL3と逆
        io.AddMouseWheelEvent(-event.wheel.x, event.wheel.y);
        break;
      }
      case SDL_EVENT_WINDOW_MOUSE_LEAVE:
      {
        // Dear ImGuiでウインドウの外を表す値
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        break;
      }
      case SDL_EVENT_WINDOW_FOCUS_GAINED:
      case SDL_EVENT_WINDOW_FOCUS_LOST:
      {
        io.AddFocusEvent(event.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
        {
          // 離した通知は移った先のウインドウに届く
          releaseForwardedKeys(state);
        }
        break;
      }
      case SDL_EVENT_KEY_DOWN:
      case SDL_EVENT_KEY_UP:
      {
        forwardKey(state, event.key);
        break;
      }
      default:
      {
        break;
      }
    }
  }

  void renderLogWindow(LogState& state)
  {
    if (state.imgui == nullptr)
    {
      return;
    }
    useContext(state);
    ImGuiIO& io = ImGui::GetIO();

    // 高DPIの画面では、点と画素の数が違う
    int width = 0;
    int height = 0;
    int pixelWidth = 0;
    int pixelHeight = 0;
    SDL_GetWindowSize(state.handle, &width, &height);
    SDL_GetWindowSizeInPixels(state.handle, &pixelWidth, &pixelHeight);
    if ((SDL_GetWindowFlags(state.handle) & SDL_WINDOW_MINIMIZED) != 0 || width <= 0 || height <= 0)
    {
      state.lastRenderNs = SDL_GetTicksNS();
      return;
    }
    io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
    io.DisplayFramebufferScale = ImVec2(static_cast<float>(pixelWidth) / static_cast<float>(width), static_cast<float>(pixelHeight) / static_cast<float>(height));

    const Uint64 now = SDL_GetTicksNS();
    const double elapsed = static_cast<double>(now - state.lastRenderNs) / static_cast<double>(SDL_NS_PER_SECOND);
    io.DeltaTime = elapsed > 0.0 ? static_cast<float>(elapsed) : 1.0f / 1000.0f;
    state.lastRenderNs = now;

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui::NewFrame();

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("Log", nullptr, flags);

    // 一番下を見ていたときだけ、行が増えても一番下を見せ続ける
    const bool followBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY();

    // 見えている行だけを描く
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(state.lines.size()));
    while (clipper.Step())
    {
      for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
      {
        const std::string& line = state.lines[static_cast<std::size_t>(i)];
        ImGui::TextUnformatted(line.data(), line.data() + line.size());
      }
    }
    clipper.End();

    if (followBottom)
    {
      ImGui::SetScrollHereY(1.0f);
    }
    ImGui::End();

    ImGui::Render();
    SDL_SetRenderDrawColor(state.renderer, 0, 0, 0, 255);
    SDL_RenderClear(state.renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), state.renderer);
    SDL_RenderPresent(state.renderer);
  }
}

#endif
