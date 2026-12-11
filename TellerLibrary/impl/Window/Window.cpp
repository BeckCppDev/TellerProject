#include <Window/WindowInternal.hpp>
#include <Asset/AssetFiles.hpp>
#include <Audio/AudioBus.hpp>
#include <Graphics/LayerState.hpp>
#include <Input/InputBus.hpp>
#include <Log/LogBus.hpp>
#include <Loop/ClockInternal.hpp>
#include <Units/ColorAccess.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <variant>

// Windows.hのマクロに書き換えられることを防ぐため、maxとminに括弧を付けること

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

    void warnNotInt([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] double value)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s() needs a value that fits in int, but %g was given, so nothing is changed", function, value);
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

    void warnUnusableSize([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] double value)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s() needs a size from 1 to %d, but %g was given, so nothing is changed", function, (std::numeric_limits<int>::max)(), value);
#endif
    }

    void warnOutsideLimits([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] int px)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s() needs a size between the minimum and maximum, but %d was given, so nothing is changed", function, px);
#endif
    }

    void warnLimitsCrossed([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] int px, [[maybe_unused]] bool isMinimum)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s() needs a size %s, but %d was given, so nothing is changed", function, isMinimum ? "not larger than the maximum" : "not smaller than the minimum", px);
#endif
    }

    // 0の方向へ切り捨てる
    // NaN、無限大、intに収まらない値は空を返す
    std::optional<int> intPx(Pixels length)
    {
      const double px = length.value();
      // 切り捨ててintの端になる値までを受け付ける
      const double lower = static_cast<double>((std::numeric_limits<int>::min)()) - 1.0;
      const double upper = static_cast<double>((std::numeric_limits<int>::max)()) + 1.0;
      // NaNは比較が常にfalseになるのでここで弾かれる
      if (!(px > lower && px < upper))
      {
        return std::nullopt;
      }
      return static_cast<int>(px);
    }

    // NaN、無限大、intに収まらない値、切り捨てて0以下になる値は空を返す
    std::optional<int> usableSizePx(Pixels length)
    {
      const double px = length.value();
      // NaNは比較が常にfalseになるのでここで弾かれる
      const double limit = static_cast<double>((std::numeric_limits<int>::max)()) + 1.0;
      if (!(px >= 1.0 && px < limit))
      {
        return std::nullopt;
      }
      return static_cast<int>(px);
    }

    // 0は制限なし
    bool isWithinLimits(int px, int minimum, int maximum)
    {
      if (minimum > 0 && px < minimum)
      {
        return false;
      }
      return maximum == 0 || px <= maximum;
    }

    // oppositeは反対側の制限で、0は制限なし
    // 使えない値は警告を出して空を返す
    std::optional<int> checkLimitPx(Pixels length, bool isMinimum, int opposite, const char* function, bool& unusableWarned, bool& crossedWarned)
    {
      const std::optional<int> px = usableSizePx(length);
      if (!px)
      {
        warnUnusableSize(unusableWarned, function, length.value());
        return std::nullopt;
      }
      const bool crossed = isMinimum ? *px > opposite : *px < opposite;
      if (opposite > 0 && crossed)
      {
        warnLimitsCrossed(crossedWarned, function, *px, isMinimum);
        return std::nullopt;
      }
      return px;
    }

    // SDL3がSDL_SetWindowSize()で縦横比を確かめる計算に合わせ、floatで四捨五入する
    int heightForWidth(double aspectRatio, int width)
    {
      const int height = static_cast<int>(SDL_roundf(static_cast<float>(width) / static_cast<float>(aspectRatio)));
      return (std::max)(height, 1);
    }

    int widthForHeight(double aspectRatio, int height)
    {
      const int width = static_cast<int>(SDL_roundf(static_cast<float>(height) * static_cast<float>(aspectRatio)));
      return (std::max)(width, 1);
    }

    // open()の前の大きさを、open()でSDL3が直す大きさと一致させる
    // SDL3のSDL_SetWindowSize()と同じく、縦横比ではみ出した辺を縮めてから最小と最大に収める
    void constrainSettingsSize(WindowSettings& settings)
    {
      int& width = settings.width;
      int& height = settings.height;
      if (settings.aspectRatio > 0.0)
      {
        const float aspect = static_cast<float>(settings.aspectRatio);
        const float now = static_cast<float>(width) / static_cast<float>(height);
        if (now > aspect)
        {
          width = static_cast<int>(SDL_roundf(static_cast<float>(height) * aspect));
        }
        else if (now < aspect)
        {
          height = static_cast<int>(SDL_roundf(static_cast<float>(width) / aspect));
        }
      }
      if (settings.minWidth > 0)
      {
        width = (std::max)(width, settings.minWidth);
      }
      if (settings.maxWidth > 0)
      {
        width = (std::min)(width, settings.maxWidth);
      }
      if (settings.minHeight > 0)
      {
        height = (std::max)(height, settings.minHeight);
      }
      if (settings.maxHeight > 0)
      {
        height = (std::min)(height, settings.maxHeight);
      }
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

    // 開いていないときと全画面の間は、位置と大きさを設定値だけで持ち、OSのウインドウには反映しない
    // 全画面の間にSDL_SetWindowPosition()を呼ぶと、SDL3はその位置を全画面から戻すときの位置にする
    bool holdsSettings(const WindowState& state)
    {
      return state.handle == nullptr || state.settings.fullscreen != FullscreenMode::windowed;
    }

    // 開いていないときと全画面の間は設定値を、それ以外は実際の値を返す
    int currentWidth(const WindowState& state)
    {
      return holdsSettings(state) ? state.settings.width : readWidth(state);
    }

    int currentHeight(const WindowState& state)
    {
      return holdsSettings(state) ? state.settings.height : readHeight(state);
    }

    int currentX(const WindowState& state)
    {
      return holdsSettings(state) ? state.settings.x : readX(state);
    }

    int currentY(const WindowState& state)
    {
      return holdsSettings(state) ? state.settings.y : readY(state);
    }

    // 以下の4つと縦横比は.smooth()の始点として読む
    // 制限がないときは今の大きさから始め、最大などが0に近い値を通ってウインドウが潰れることを防ぐ
    int readMinWidth(const WindowState& state)
    {
      return state.settings.minWidth > 0 ? state.settings.minWidth : currentWidth(state);
    }

    int readMinHeight(const WindowState& state)
    {
      return state.settings.minHeight > 0 ? state.settings.minHeight : currentHeight(state);
    }

    int readMaxWidth(const WindowState& state)
    {
      return state.settings.maxWidth > 0 ? state.settings.maxWidth : currentWidth(state);
    }

    int readMaxHeight(const WindowState& state)
    {
      return state.settings.maxHeight > 0 ? state.settings.maxHeight : currentHeight(state);
    }

    double readAspectRatio(const WindowState& state)
    {
      if (state.settings.aspectRatio > 0.0)
      {
        return state.settings.aspectRatio;
      }
      return static_cast<double>(currentWidth(state)) / static_cast<double>(currentHeight(state));
    }

    // 0xRRGGBBの整数はdoubleで誤差なく表せる
    double readBackgroundColor(const WindowState& state)
    {
      return static_cast<double>(ColorAccess::toRgb(state.settings.backgroundColor));
    }

    void applyBackgroundColor(WindowState& state, double rgb)
    {
      // 描くたびにこの値で塗る
      state.settings.backgroundColor = ColorAccess::fromRgb(static_cast<std::uint32_t>(rgb));
    }

    // 大きさの変更から次の描画までの間、Windowsでは前の絵が拡大されずに左上に残る
    // 残る絵を黒にするため、全画面とウインドウを切り替える直前に呼ぶ
    // 映る前に大きさを変えると前の絵が残るので、映るまで待つ
    void presentBlack(WindowState& state)
    {
      if (state.renderer == nullptr)
      {
        return;
      }
      SDL_SetRenderDrawColor(state.renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);

      // 垂直同期では、2回目のSDL_RenderPresent()が1回目の絵が映るまで待つ
      SDL_SetRenderVSync(state.renderer, 1);
      for (int i = 0; i < 2; ++i)
      {
        SDL_RenderClear(state.renderer);
        SDL_RenderPresent(state.renderer);
      }
      SDL_SetRenderVSync(state.renderer, 0);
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

    // 全画面にする直前に呼ぶ
    // プレイヤーが変えた位置と大きさも戻せるよう、今の値を設定値に写す
    void rememberWindowedRect(WindowState& state)
    {
      WindowSettings& settings = state.settings;
      settings.width = readWidth(state);
      settings.height = readHeight(state);
      settings.x = readX(state);
      settings.y = readY(state);
    }

    // 全画面を解いた直後に呼ぶ
    void restoreWindowedRect(WindowState& state)
    {
      const WindowSettings& settings = state.settings;
      SDL_SetWindowSize(state.handle, settings.width, settings.height);
      // OSやSDL3が大きさを直すことがあるので読み直す
      const OsWindowState after = readOsWindowState(state.handle);
      const DesktopOrigin origin = readDesktopOrigin();
      SDL_SetWindowPosition(state.handle, toSdlX(settings.x, after.width, origin), toSdlY(settings.y, after.height, origin));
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
        // 縦横比を保ってウインドウに収まる最大の大きさにし、整数倍に限らない
        if (!SDL_SetRenderLogicalPresentation(state.renderer, state.gameWidth, state.gameHeight, SDL_LOGICAL_PRESENTATION_LETTERBOX))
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
      state.minWidthTransition.cancel();
      state.minHeightTransition.cancel();
      state.maxWidthTransition.cancel();
      state.maxHeightTransition.cancel();
      state.aspectRatioTransition.cancel();
      state.backgroundColorTransition.cancel();

      removeDrawTarget(state);

      // 閉じた後に届く通知はウインドウを特定できず捨てるので、ここで離したことにする
      releaseWindowKeys(state.owner);

      // 裏で動かし続ける設定では、音は利用者が止めるまで鳴り続ける
      if (state.settings.closeBehavior == CloseBehavior::quit)
      {
        stopWindowAudio(state.owner);
      }

      // GPU上の画像はrendererと一緒に消える
      state.textures.clear();
      if (state.renderer != nullptr)
      {
        SDL_DestroyRenderer(state.renderer);
        state.renderer = nullptr;
      }

      SDL_DestroyWindow(state.handle);
      state.handle = nullptr;
    }

    // SDL3は大きさを変えても左上を保つので、resizeの後に位置を決め直して中心を保つ
    // 開いているときだけ呼ぶ
    template <typename F>
    void resizeKeepingCenter(WindowState& state, F&& resize)
    {
      const DesktopOrigin origin = readDesktopOrigin();
      const OsWindowState before = readOsWindowState(state.handle);
      const int centerX = toTellerX(before.x, before.width, origin);
      const int centerY = toTellerY(before.y, before.height, origin);
      resize();
      // OSやSDL3が大きさを直すことがあるので読み直す
      const OsWindowState after = readOsWindowState(state.handle);
      SDL_SetWindowPosition(state.handle, toSdlX(centerX, after.width, origin), toSdlY(centerY, after.height, origin));
    }

    void applyWidth(WindowState& state, int px)
    {
      WindowSettings& settings = state.settings;
      settings.width = px;
      // 縦横比を固定しているときは高さも変える
      const bool keepsRatio = settings.aspectRatio > 0.0;
      if (keepsRatio)
      {
        settings.height = heightForWidth(settings.aspectRatio, px);
      }
      if (holdsSettings(state))
      {
        return;
      }
      resizeKeepingCenter(state, [&]
      {
        // もう一方の軸はプレイヤーが変えている可能性があるので実際の値を使う
        const int height = keepsRatio ? settings.height : readHeight(state);
        SDL_SetWindowSize(state.handle, px, height);
      });
    }

    void applyHeight(WindowState& state, int px)
    {
      WindowSettings& settings = state.settings;
      settings.height = px;
      const bool keepsRatio = settings.aspectRatio > 0.0;
      if (keepsRatio)
      {
        settings.width = widthForHeight(settings.aspectRatio, px);
      }
      if (holdsSettings(state))
      {
        return;
      }
      resizeKeepingCenter(state, [&]
      {
        const int width = keepsRatio ? settings.width : readWidth(state);
        SDL_SetWindowSize(state.handle, width, px);
      });
    }

    // SDL3はsetOnOsの中で今の大きさを制限に収め直す
    // 開いていないときと全画面の間は、設定値の大きさを同じように直す
    template <typename F>
    void applySizeLimit(WindowState& state, F&& setOnOs)
    {
      if (holdsSettings(state))
      {
        constrainSettingsSize(state.settings);
        if (state.handle != nullptr)
        {
          // 全画面の間はSDL3が大きさを変えないので、制限だけを伝える
          setOnOs();
        }
        return;
      }
      resizeKeepingCenter(state, setOnOs);
    }

    void applyMinimumSize(WindowState& state)
    {
      WindowSettings& settings = state.settings;
      applySizeLimit(state, [&]
      {
        if (!SDL_SetWindowMinimumSize(state.handle, settings.minWidth, settings.minHeight))
        {
          logError("SDL_SetWindowMinimumSize");
        }
      });
    }

    void applyMaximumSize(WindowState& state)
    {
      WindowSettings& settings = state.settings;
      applySizeLimit(state, [&]
      {
        if (!SDL_SetWindowMaximumSize(state.handle, settings.maxWidth, settings.maxHeight))
        {
          logError("SDL_SetWindowMaximumSize");
        }
      });
    }

    void applyAspectRatioSetting(WindowState& state)
    {
      WindowSettings& settings = state.settings;
      applySizeLimit(state, [&]
      {
        // 最小と最大に同じ値を渡すと、その比に固定する
        const float aspect = static_cast<float>(settings.aspectRatio);
        if (!SDL_SetWindowAspectRatio(state.handle, aspect, aspect))
        {
          logError("SDL_SetWindowAspectRatio");
        }
      });
    }

    // 以下の5つは0で制限を外す
    void applyMinWidth(WindowState& state, int px)
    {
      state.settings.minWidth = px;
      applyMinimumSize(state);
    }

    void applyMinHeight(WindowState& state, int px)
    {
      state.settings.minHeight = px;
      applyMinimumSize(state);
    }

    void applyMaxWidth(WindowState& state, int px)
    {
      state.settings.maxWidth = px;
      applyMaximumSize(state);
    }

    void applyMaxHeight(WindowState& state, int px)
    {
      state.settings.maxHeight = px;
      applyMaximumSize(state);
    }

    void applyAspectRatio(WindowState& state, double ratio)
    {
      state.settings.aspectRatio = ratio;
      applyAspectRatioSetting(state);
    }

    void applyX(WindowState& state, int px)
    {
      state.settings.x = px;
      if (holdsSettings(state))
      {
        return;
      }
      const OsWindowState now = readOsWindowState(state.handle);
      SDL_SetWindowPosition(state.handle, toSdlX(px, now.width, readDesktopOrigin()), now.y);
    }

    void applyY(WindowState& state, int px)
    {
      state.settings.y = px;
      if (holdsSettings(state))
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

    // 小数のまま扱う値に使う
    Transition::Handlers makeRealHandlers(WindowState& state, double (*read)(const WindowState&), void (*apply)(WindowState&, double))
    {
      return {
        .read = [&state, read]
        {
          return read(state);
        },
        .apply = [&state, apply](double value)
        {
          apply(state, value);
        },
        .canSmooth = [&state]
        {
          return canSmooth(state);
        },
      };
    }

    Transition::Handlers makeColorHandlers(WindowState& state)
    {
      Transition::Handlers handlers = makeRealHandlers(state, readBackgroundColor, applyBackgroundColor);
      handlers.mix = mixRgb;
      return handlers;
    }

    // 作れなかったときもnullptrを覚え、毎周期作り直さない
    SDL_Texture* textureOf(WindowState& state, const ImageData& image)
    {
      if (const auto found = state.textures.find(&image); found != state.textures.end())
      {
        return found->second;
      }
      SDL_Texture* texture = SDL_CreateTextureFromSurface(state.renderer, image.surface);
      if (texture == nullptr)
      {
        logError("SDL_CreateTextureFromSurface");
      }
      else
      {
        // ドット絵をにじませない
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);

        // アルファのない形式ではSDL3がSDL_BLENDMODE_NONEにし、setOpacity()が効かなくなる
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
      }
      state.textures.emplace(&image, texture);
      return texture;
    }

    double snapToPixel(double value)
    {
      return std::floor(value + 0.5);
    }

    // centerXとcenterYは画面の中央のSDL3の座標
    // image.lookにない値はimage.drawnの今の値で描く
    void renderImage(WindowState& state, const ImageToRender& image, double centerX, double centerY)
    {
      const DrawnImageState& drawn = *image.drawn;
      const ImageLook& look = image.look;
      if (!drawn.visible)
      {
        return;
      }
      SDL_Texture* texture = textureOf(state, currentFrame(drawn));
      if (texture == nullptr)
      {
        return;
      }

      const AnchorRatio ratio = anchorRatio(drawn.anchor);

      // 半端な大きさの画像が動くたびに1px伸び縮みしないよう、大きさは位置と別にそろえる
      const double width = snapToPixel(scaledWidth(drawn, look));
      const double height = snapToPixel(scaledHeight(drawn, look));
      if (width <= 0.0 || height <= 0.0)
      {
        return;
      }

      // 左上を整数のピクセルにそろえる
      const double left = snapToPixel(centerX + look.x - ratio.x * width);
      const double top = snapToPixel(centerY - look.y - ratio.y * height);
      const SDL_FRect destination{ static_cast<float>(left), static_cast<float>(top), static_cast<float>(width), static_cast<float>(height) };

      // destinationの左上から測る
      const SDL_FPoint pivot{ static_cast<float>(ratio.x * width), static_cast<float>(ratio.y * height) };

      // SDL3の反転はdestinationを動かさない
      int flip = SDL_FLIP_NONE;
      if (drawn.flipX)
      {
        flip |= SDL_FLIP_HORIZONTAL;
      }
      if (drawn.flipY)
      {
        flip |= SDL_FLIP_VERTICAL;
      }

      // テクスチャは出したもの全てで共有するので、描くたびに入れ直す
      const double opacity = std::clamp(look.opacity, 0.0, 100.0);
      SDL_SetTextureAlphaModFloat(texture, static_cast<float>(opacity / 100.0));

      // SDL3の角度も度で時計回りが正
      SDL_RenderTextureRotated(state.renderer, texture, nullptr, &destination, look.rotation, &pivot, static_cast<SDL_FlipMode>(flip));
    }

    // 文字の絵は白なので、描くたびに色と濃さを掛ける
    void renderText(WindowState& state, const TextToRender& text, double centerX, double centerY)
    {
      for (const GlyphQuad& quad : glyphQuads(text, centerX, centerY))
      {
        if (quad.width <= 0.0f || quad.height <= 0.0f)
        {
          continue;
        }
        SDL_Texture* texture = textureOf(state, *quad.image);
        if (texture == nullptr)
        {
          continue;
        }
        // テクスチャは同じ文字を描く全ての文で共有するので、描くたびに入れ直す
        SDL_SetTextureColorMod(texture, static_cast<Uint8>(quad.rgb >> 16), static_cast<Uint8>(quad.rgb >> 8), static_cast<Uint8>(quad.rgb));
        SDL_SetTextureAlphaMod(texture, quad.alpha);
        const SDL_FRect destination{ quad.left, quad.top, quad.width, quad.height };
        SDL_RenderTexture(state.renderer, texture, nullptr, &destination);
      }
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
    : widthTransition(makeHandlers(*this, currentWidth, applyWidth))
    , heightTransition(makeHandlers(*this, currentHeight, applyHeight))
    , xTransition(makeHandlers(*this, currentX, applyX))
    , yTransition(makeHandlers(*this, currentY, applyY))
    , screenWidthTransition(makeHandlers(*this, readScreenWidth, applyScreenWidth))
    , screenHeightTransition(makeHandlers(*this, readScreenHeight, applyScreenHeight))
    , minWidthTransition(makeHandlers(*this, readMinWidth, applyMinWidth))
    , minHeightTransition(makeHandlers(*this, readMinHeight, applyMinHeight))
    , maxWidthTransition(makeHandlers(*this, readMaxWidth, applyMaxWidth))
    , maxHeightTransition(makeHandlers(*this, readMaxHeight, applyMaxHeight))
    , aspectRatioTransition(makeRealHandlers(*this, readAspectRatio, applyAspectRatio))
    , backgroundColorTransition(makeColorHandlers(*this))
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

  void WindowState::render(double alpha)
  {
    if (renderer == nullptr)
    {
      return;
    }

    int screenWidth = gameWidth;
    int screenHeight = gameHeight;
    Color background = settings.backgroundColor;
    if (hasPrevious)
    {
      screenWidth = static_cast<int>(std::lround(interpolate(previousGameWidth, gameWidth, alpha)));
      screenHeight = static_cast<int>(std::lround(interpolate(previousGameHeight, gameHeight, alpha)));
      const double rgb = mixRgb(static_cast<double>(ColorAccess::toRgb(previousBackgroundColor)), static_cast<double>(ColorAccess::toRgb(background)), alpha);
      background = ColorAccess::fromRgb(static_cast<std::uint32_t>(rgb));
    }

    if (settings.resizeMode == Resize::scale)
    {
      // 補間した大きさで拡大させる
      if (!SDL_SetRenderLogicalPresentation(renderer, screenWidth, screenHeight, SDL_LOGICAL_PRESENTATION_LETTERBOX))
      {
        logError("SDL_SetRenderLogicalPresentation");
      }
    }
    else
    {
      // expandは見える範囲が変わるので、今の大きさを使う
      SDL_GetCurrentRenderOutputSize(renderer, &screenWidth, &screenHeight);
    }

    // 黒い帯の部分も含めて塗る
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
    SDL_RenderClear(renderer);

    SDL_SetRenderDrawColor(renderer, background.r(), background.g(), background.b(), SDL_ALPHA_OPAQUE);
    const SDL_FRect screen{ 0.0f, 0.0f, static_cast<float>(screenWidth), static_cast<float>(screenHeight) };
    SDL_RenderFillRect(renderer, &screen);

    // 層は作った順に奥から描く
    const double centerX = screenWidth / 2.0;
    const double centerY = screenHeight / 2.0;
    for (const LayerState* layer : allLayers())
    {
      if (layer->window != owner)
      {
        continue;
      }
      // 画像と文は、同じ層の中で重なる順に混ぜて描く
      for (const ItemToRender& item : drawingOrder(*layer, alpha))
      {
        if (const ImageToRender* image = std::get_if<ImageToRender>(&item.item))
        {
          renderImage(*this, *image, centerX, centerY);
        }
        else
        {
          renderText(*this, std::get<TextToRender>(item.item), centerX, centerY);
        }
      }
    }

    SDL_RenderPresent(renderer);
  }

  void WindowState::rememberValues()
  {
    previousGameWidth = gameWidth;
    previousGameHeight = gameHeight;
    previousBackgroundColor = settings.backgroundColor;
    hasPrevious = true;
  }

  void WindowState::onImageReleased(const ImageData* image)
  {
    const auto found = textures.find(image);
    if (found == textures.end())
    {
      return;
    }
    if (found->second != nullptr)
    {
      SDL_DestroyTexture(found->second);
    }
    textures.erase(found);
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
      // Logのウインドウ宛てはLogが処理する
      if (deliverLogEvent(event))
      {
        continue;
      }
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

  int wrapScreenWidth(const Window& window)
  {
    const WindowState& state = WindowAccess::stateOf(window);
    if (state.settings.resizeMode == Resize::scale)
    {
      return static_cast<int>(state.screenWidthTransition.destination());
    }

    // render()と同じく今の描き先の大きさを読む
    int width = 0;
    int height = 0;
    if (state.renderer != nullptr && SDL_GetCurrentRenderOutputSize(state.renderer, &width, &height))
    {
      return width;
    }
    // 開く前は描かないので、開いたときの大きさになる設定値で代える
    return state.settings.width;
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
    // 警告は理由ごとに1回出す
    const std::optional<int> checkedWidth = Internal::intPx(width);
    const std::optional<int> checkedHeight = Internal::intPx(height);
    int widthPx = Internal::defaultWidth;
    int heightPx = Internal::defaultHeight;
    if (!checkedWidth || !checkedHeight)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: the width and height must fit in int, but %g x %g was given, so %d x %d is used", width.value(), height.value(), Internal::defaultWidth, Internal::defaultHeight);
      }
#endif
    }
    else if (*checkedWidth <= 0 || *checkedHeight <= 0)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: the width and height must be greater than 0, but %g x %g was given, so %d x %d is used", width.value(), height.value(), Internal::defaultWidth, Internal::defaultHeight);
      }
#endif
    }
    else
    {
      widthPx = *checkedWidth;
      heightPx = *checkedHeight;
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
    SDL_DestroySurface(state_->icon);
    // 層、入力、チャンネル、ログは、消えたWindowのアドレスを持ち続けないよう切り離す
    Internal::disconnectLayers(this);
    Internal::disconnectInputs(this);
    Internal::disconnectChannels(this);
    Internal::disconnectLogs(this);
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

    if (state_->icon != nullptr && !SDL_SetWindowIcon(state_->handle, state_->icon))
    {
      Internal::logError("SDL_SetWindowIcon");
    }

    state_->renderer = SDL_CreateRenderer(state_->handle, nullptr);
    if (state_->renderer == nullptr)
    {
      Internal::logError("SDL_CreateRenderer");
    }
    Internal::applyResizeMode(*state_);

    // 閉じる前の値との間を補間しない
    state_->hasPrevious = false;
    Internal::addDrawTarget(*state_);

    // 設定値の大きさは直してあるので、ここで大きさは変わらない
    if (settings.minWidth > 0 || settings.minHeight > 0)
    {
      Internal::applyMinimumSize(*state_);
    }
    if (settings.maxWidth > 0 || settings.maxHeight > 0)
    {
      Internal::applyMaximumSize(*state_);
    }
    if (settings.aspectRatio > 0.0)
    {
      Internal::applyAspectRatioSetting(*state_);
    }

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

  void Window::setIcon(AssetPath path)
  {
    // 実行ファイルの隣になければ、パスを書いたcppのフォルダから探す
    const std::filesystem::path sourceDirectory = Internal::toPath(path.location().file_name()).parent_path();
    const std::string resolved = Internal::resolveAssetPath(Internal::toPath(path.path()), sourceDirectory);

    // 読めなかったときは前のアイコンを残す
    SDL_Surface* icon = SDL_LoadPNG(resolved.c_str());
    if (icon == nullptr)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: setIcon() failed to load %s: %s", resolved.c_str(), SDL_GetError());
      }
#endif
      return;
    }

    SDL_DestroySurface(state_->icon);
    state_->icon = icon;

    // 開いていなければopen()で付ける
    if (state_->handle != nullptr && !SDL_SetWindowIcon(state_->handle, icon))
    {
      Internal::logError("SDL_SetWindowIcon");
    }
  }

  int Window::getWidth() const
  {
    return Internal::currentWidth(*state_);
  }

  int Window::getHeight() const
  {
    return Internal::currentHeight(*state_);
  }

  Change Window::setWidth(Pixels width)
  {
    const std::optional<int> px = Internal::intPx(width);
    if (!px)
    {
      static bool warned = false;
      Internal::warnNotInt(warned, "setWidth", width.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    if (*px <= 0)
    {
      static bool warned = false;
      Internal::warnNotPositive(warned, "setWidth", width.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    if (!Internal::isWithinLimits(*px, state_->settings.minWidth, state_->settings.maxWidth))
    {
      static bool warned = false;
      Internal::warnOutsideLimits(warned, "setWidth", *px);
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->widthTransition, *px);
  }

  Change Window::setHeight(Pixels height)
  {
    const std::optional<int> px = Internal::intPx(height);
    if (!px)
    {
      static bool warned = false;
      Internal::warnNotInt(warned, "setHeight", height.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    if (*px <= 0)
    {
      static bool warned = false;
      Internal::warnNotPositive(warned, "setHeight", height.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    if (!Internal::isWithinLimits(*px, state_->settings.minHeight, state_->settings.maxHeight))
    {
      static bool warned = false;
      Internal::warnOutsideLimits(warned, "setHeight", *px);
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->heightTransition, *px);
  }

  int Window::getMinWidth() const
  {
    return state_->settings.minWidth;
  }

  int Window::getMinHeight() const
  {
    return state_->settings.minHeight;
  }

  int Window::getMaxWidth() const
  {
    return state_->settings.maxWidth;
  }

  int Window::getMaxHeight() const
  {
    return state_->settings.maxHeight;
  }

  // 警告は理由ごとに1回出す
  Change Window::setMinWidth(Pixels width)
  {
    static bool unusableWarned = false;
    static bool crossedWarned = false;
    const std::optional<int> px = Internal::checkLimitPx(width, true, state_->settings.maxWidth, "setMinWidth", unusableWarned, crossedWarned);
    if (!px)
    {
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->minWidthTransition, *px);
  }

  Change Window::setMinHeight(Pixels height)
  {
    static bool unusableWarned = false;
    static bool crossedWarned = false;
    const std::optional<int> px = Internal::checkLimitPx(height, true, state_->settings.maxHeight, "setMinHeight", unusableWarned, crossedWarned);
    if (!px)
    {
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->minHeightTransition, *px);
  }

  Change Window::setMaxWidth(Pixels width)
  {
    static bool unusableWarned = false;
    static bool crossedWarned = false;
    const std::optional<int> px = Internal::checkLimitPx(width, false, state_->settings.minWidth, "setMaxWidth", unusableWarned, crossedWarned);
    if (!px)
    {
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->maxWidthTransition, *px);
  }

  Change Window::setMaxHeight(Pixels height)
  {
    static bool unusableWarned = false;
    static bool crossedWarned = false;
    const std::optional<int> px = Internal::checkLimitPx(height, false, state_->settings.minHeight, "setMaxHeight", unusableWarned, crossedWarned);
    if (!px)
    {
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->maxHeightTransition, *px);
  }

  // 変化の途中なら打ち切る
  void Window::setMinWidth(NoLimit)
  {
    state_->minWidthTransition.setNow(0.0);
  }

  void Window::setMinHeight(NoLimit)
  {
    state_->minHeightTransition.setNow(0.0);
  }

  void Window::setMaxWidth(NoLimit)
  {
    state_->maxWidthTransition.setNow(0.0);
  }

  void Window::setMaxHeight(NoLimit)
  {
    state_->maxHeightTransition.setNow(0.0);
  }

  double Window::getAspectRatio() const
  {
    return state_->settings.aspectRatio;
  }

  Change Window::setAspectRatio(int width, int height)
  {
    if (width <= 0 || height <= 0)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: setAspectRatio() needs a width and height greater than 0, but %d:%d was given, so nothing is changed", width, height);
      }
#endif
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->aspectRatioTransition, static_cast<double>(width) / static_cast<double>(height));
  }

  void Window::setAspectRatio(NoLimit)
  {
    state_->aspectRatioTransition.setNow(0.0);
  }

  Color Window::getBackgroundColor() const
  {
    return state_->settings.backgroundColor;
  }

  Change Window::setBackgroundColor(Color color)
  {
    return Change(state_->backgroundColorTransition, static_cast<double>(Internal::ColorAccess::toRgb(color)));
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
    const std::optional<int> px = Internal::intPx(width);
    if (!px)
    {
      static bool warned = false;
      Internal::warnNotInt(warned, "setScreenWidth", width.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    if (*px <= 0)
    {
      static bool warned = false;
      Internal::warnNotPositive(warned, "setScreenWidth", width.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->screenWidthTransition, *px);
  }

  Change Window::setScreenHeight(Pixels height)
  {
    if (state_->settings.resizeMode == Resize::expand)
    {
      static bool warned = false;
      Internal::warnIgnoredInExpand(warned, "setScreenHeight");
      return Change(state_->ignoredTransition, 0.0);
    }
    const std::optional<int> px = Internal::intPx(height);
    if (!px)
    {
      static bool warned = false;
      Internal::warnNotInt(warned, "setScreenHeight", height.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    if (*px <= 0)
    {
      static bool warned = false;
      Internal::warnNotPositive(warned, "setScreenHeight", height.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->screenHeightTransition, *px);
  }

  int Window::getX() const
  {
    return Internal::currentX(*state_);
  }

  int Window::getY() const
  {
    return Internal::currentY(*state_);
  }

  Change Window::setX(Pixels x)
  {
    const std::optional<int> px = Internal::intPx(x);
    if (!px)
    {
      static bool warned = false;
      Internal::warnNotInt(warned, "setX", x.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->xTransition, *px);
  }

  Change Window::setY(Pixels y)
  {
    const std::optional<int> px = Internal::intPx(y);
    if (!px)
    {
      static bool warned = false;
      Internal::warnNotInt(warned, "setY", y.value());
      return Change(state_->ignoredTransition, 0.0);
    }
    return Change(state_->yTransition, *px);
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
    Internal::WindowState& state = *state_;
    if (state.handle == nullptr)
    {
      state.settings.fullscreen = mode;
      return;
    }

    // 全画面の間に呼び直したときに画面いっぱいの形を写さないよう、切り替わるときだけ写す
    const bool wasFullscreen = state.settings.fullscreen != FullscreenMode::windowed;
    const bool toFullscreen = mode != FullscreenMode::windowed;
    if (!wasFullscreen && toFullscreen)
    {
      Internal::rememberWindowedRect(state);
    }
    state.settings.fullscreen = mode;
    if (wasFullscreen != toFullscreen)
    {
      Internal::presentBlack(state);
    }
    Internal::applyFullscreen(state);
    if (wasFullscreen && !toFullscreen)
    {
      Internal::restoreWindowedRect(state);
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
