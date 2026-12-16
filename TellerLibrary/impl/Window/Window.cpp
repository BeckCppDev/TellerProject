#include <Asset/AssetFiles.hpp>
#include <Audio/AudioBus.hpp>
#include <Graphics/LayerState.hpp>
#include <Input/InputBus.hpp>
#include <Log/LogBus.hpp>
#include <Loop/ClockInternal.hpp>
#include <System/EventPump.hpp>
#include <System/WindowMove.hpp>
#include <Units/ColorAccess.hpp>
#include <Window/WindowInternal.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// maxとminの括弧はWindows.hのマクロ対策

namespace Teller::Internal {
namespace {
constexpr const char *statePropertyName = "Teller.WindowState";

constexpr const char *defaultTitle =
    "No name? How avant-garde! I'll call it \"Untitled\" for now.";

// 本家と同じ解像度
constexpr int defaultWidth = 640;
constexpr int defaultHeight = 480;

// Releaseでも出力
void logError(const char *what) {
  SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s failed: %s",
               what, SDL_GetError());
}

void warnNotPositive([[maybe_unused]] bool &warned,
                     [[maybe_unused]] const char *function,
                     [[maybe_unused]] double value) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::Window: %s(%g) needs 1 or more", function, value);
#endif
}

void warnNotInt([[maybe_unused]] bool &warned,
                [[maybe_unused]] const char *function,
                [[maybe_unused]] double value) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s(%g) is invalid",
              function, value);
#endif
}

void warnIgnoredInExpand([[maybe_unused]] bool &warned,
                         [[maybe_unused]] const char *function) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::Window: %s() is invalid in Resize::expand", function);
#endif
}

void warnUnusableSize([[maybe_unused]] bool &warned,
                      [[maybe_unused]] const char *function,
                      [[maybe_unused]] double value) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::Window: %s(%g) needs 1 to %d", function, value,
              (std::numeric_limits<int>::max)());
#endif
}

void warnOutsideLimits([[maybe_unused]] bool &warned,
                       [[maybe_unused]] const char *function,
                       [[maybe_unused]] int px) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::Window: %s(%d) is outside the limits", function, px);
#endif
}

void warnLimitsCrossed([[maybe_unused]] bool &warned,
                       [[maybe_unused]] const char *function,
                       [[maybe_unused]] int px,
                       [[maybe_unused]] bool isMinimum) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Window: %s(%d) is %s",
              function, px,
              isMinimum ? "over the maximum" : "under the minimum");
#endif
}

// 0方向へ切り捨て(範囲外は空)
std::optional<int> intPx(Pixels length) {
  const double px = length.value();
  // 切り捨て後に範囲内なら可
  const double lower =
      static_cast<double>((std::numeric_limits<int>::min)()) - 1.0;
  const double upper =
      static_cast<double>((std::numeric_limits<int>::max)()) + 1.0;
  if (!(px > lower && px < upper)) { // NaNも拒否
    return std::nullopt;
  }
  return static_cast<int>(px);
}

// 1未満は空
std::optional<int> usableSizePx(Pixels length) {
  const double px = length.value();
  const double limit =
      static_cast<double>((std::numeric_limits<int>::max)()) + 1.0;
  if (!(px >= 1.0 && px < limit)) { // NaNも拒否
    return std::nullopt;
  }
  return static_cast<int>(px);
}

// 0は制限なし
int clampToLimits(int px, int minimum, int maximum) {
  if (minimum > 0) {
    px = (std::max)(px, minimum);
  }
  if (maximum > 0) {
    px = (std::min)(px, maximum);
  }
  return px;
}

// oppositeは反対側の制限(0は制限なし)
std::optional<int> checkLimitPx(Pixels length, bool isMinimum, int opposite,
                                const char *function, bool &unusableWarned,
                                bool &crossedWarned) {
  const std::optional<int> px = usableSizePx(length);
  if (!px) {
    warnUnusableSize(unusableWarned, function, length.value());
    return std::nullopt;
  }
  const bool crossed = isMinimum ? *px > opposite : *px < opposite;
  if (opposite > 0 && crossed) {
    warnLimitsCrossed(crossedWarned, function, *px, isMinimum);
    return std::nullopt;
  }
  return px;
}

// SDL_SetWindowSize()と同じ丸め
int heightForWidth(double aspectRatio, int width) {
  const int height = static_cast<int>(
      SDL_roundf(static_cast<float>(width) / static_cast<float>(aspectRatio)));
  return (std::max)(height, 1);
}

int widthForHeight(double aspectRatio, int height) {
  const int width = static_cast<int>(
      SDL_roundf(static_cast<float>(height) * static_cast<float>(aspectRatio)));
  return (std::max)(width, 1);
}

// SDL_SetWindowSize()と同じ順序
void constrainSize(const WindowSettings &settings, int &width, int &height) {
  if (settings.aspectRatio > 0.0) {
    const float aspect = static_cast<float>(settings.aspectRatio);
    const float now = static_cast<float>(width) / static_cast<float>(height);
    if (now > aspect) {
      width = static_cast<int>(SDL_roundf(static_cast<float>(height) * aspect));
    } else if (now < aspect) {
      height = static_cast<int>(SDL_roundf(static_cast<float>(width) / aspect));
    }
  }
  width = clampToLimits(width, settings.minWidth, settings.maxWidth);
  height = clampToLimits(height, settings.minHeight, settings.maxHeight);
}

// 開いている全てのWindow
std::vector<WindowState *> &openWindows() {
  // 破棄順対策
  static auto *instance = new std::vector<WindowState *>;
  return *instance;
}

// Windowごとに呼び出し可
bool ensureVideo(WindowState &state) {
  if (state.videoInitialized) {
    return true;
  }
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    logError("SDL_InitSubSystem");
    return false;
  }
  state.videoInitialized = true;
  return true;
}

// SDL3の座標
struct OsWindowState {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
};

// TASの差し替え箇所(以下3つ)
OsWindowState readOsWindowState(const WindowState &state) {
  if (state.gathersMoves) { // 移動前の移動先
    const SDL_Rect &area = state.gatheredArea;
    return {area.x, area.y, area.w, area.h};
  }
  OsWindowState result;
  SDL_GetWindowPosition(state.handle, &result.x, &result.y);
  SDL_GetWindowSize(state.handle, &result.width, &result.height);
  return result;
}

bool readOsHeld(const WindowState &state) {
  return state.handle == heldWindow();
}

// ensureVideo()の後に限る
SDL_Rect readMainDisplayBounds() {
  SDL_Rect bounds{};
  if (!SDL_GetDisplayBounds(SDL_GetPrimaryDisplay(), &bounds)) {
    logError("SDL_GetDisplayBounds");
  }
  return bounds;
}

void setOsWindowSize(WindowState &state, int width, int height) {
  if (state.gathersMoves) {
    constrainSize(state.settings, width, height);
    state.gatheredArea.w = width;
    state.gatheredArea.h = height;
    return;
  }
  SDL_SetWindowSize(state.handle, width, height);
}

void setOsWindowPosition(WindowState &state, int x, int y) {
  if (state.gathersMoves) {
    state.gatheredArea.x = x;
    state.gatheredArea.y = y;
    return;
  }
  SDL_SetWindowPosition(state.handle, x, y);
}

// メインディスプレイの中央
// SDL3の座標(左上が原点 下が正)
struct DesktopOrigin {
  int x = 0;
  int y = 0;
};

DesktopOrigin readDesktopOrigin() {
  const SDL_Rect bounds = readMainDisplayBounds();
  return {bounds.x + bounds.w / 2, bounds.y + bounds.h / 2};
}

// 往復時の誤差防止
int toTellerX(int sdlX, int width, const DesktopOrigin &origin) {
  return sdlX + width / 2 - origin.x;
}

int toTellerY(int sdlY, int height, const DesktopOrigin &origin) {
  return origin.y - (sdlY + height / 2);
}

int toSdlX(int tellerX, int width, const DesktopOrigin &origin) {
  return origin.x + tellerX - width / 2;
}

int toSdlY(int tellerY, int height, const DesktopOrigin &origin) {
  return origin.y - tellerY - height / 2;
}

// 開いている間のみ
int readWidth(const WindowState &state) {
  return readOsWindowState(state).width;
}

int readHeight(const WindowState &state) {
  return readOsWindowState(state).height;
}

int readX(const WindowState &state) {
  const OsWindowState now = readOsWindowState(state);
  return toTellerX(now.x, now.width, readDesktopOrigin());
}

int readY(const WindowState &state) {
  const OsWindowState now = readOsWindowState(state);
  return toTellerY(now.y, now.height, readDesktopOrigin());
}

int readScreenWidth(const WindowState &state) { return state.gameWidth; }

int readScreenHeight(const WindowState &state) { return state.gameHeight; }

// 位置と大きさの反映の保留中
// 全画面中の復帰位置の保護
bool holdsSettings(const WindowState &state) {
  return state.handle == nullptr || state.settings.fullscreen;
}

int currentWidth(const WindowState &state) {
  return holdsSettings(state) ? state.settings.width : readWidth(state);
}

int currentHeight(const WindowState &state) {
  return holdsSettings(state) ? state.settings.height : readHeight(state);
}

int currentX(const WindowState &state) {
  return holdsSettings(state) ? state.settings.x : readX(state);
}

int currentY(const WindowState &state) {
  return holdsSettings(state) ? state.settings.y : readY(state);
}

// .smooth()の始点(制限なしなら現在の大きさ)
int readMinWidth(const WindowState &state) {
  return state.settings.minWidth > 0 ? state.settings.minWidth
                                     : currentWidth(state);
}

int readMinHeight(const WindowState &state) {
  return state.settings.minHeight > 0 ? state.settings.minHeight
                                      : currentHeight(state);
}

int readMaxWidth(const WindowState &state) {
  return state.settings.maxWidth > 0 ? state.settings.maxWidth
                                     : currentWidth(state);
}

int readMaxHeight(const WindowState &state) {
  return state.settings.maxHeight > 0 ? state.settings.maxHeight
                                      : currentHeight(state);
}

double readAspectRatio(const WindowState &state) {
  if (state.settings.aspectRatio > 0.0) {
    return state.settings.aspectRatio;
  }
  return static_cast<double>(currentWidth(state)) /
         static_cast<double>(currentHeight(state));
}

double readBackgroundColor(const WindowState &state) {
  return static_cast<double>(
      ColorAccess::toRgb(state.settings.backgroundColor));
}

void applyBackgroundColor(WindowState &state, double rgb) {
  state.settings.backgroundColor =
      ColorAccess::fromRgb(static_cast<std::uint32_t>(rgb));
}

// 全画面切り替え時の残像防止
void presentBlack(WindowState &state) {
  if (state.renderer == nullptr) {
    return;
  }
  SDL_SetRenderDrawColor(state.renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);

  SDL_SetRenderVSync(state.renderer, 1);
  for (int i = 0; i < 2; ++i) { // 1回目の表示完了待ち
    SDL_RenderClear(state.renderer);
    SDL_RenderPresent(state.renderer);
  }
  SDL_SetRenderVSync(state.renderer, 0);
}

void applyFullscreen(WindowState &state) {
  const bool isFullscreen =
      (SDL_GetWindowFlags(state.handle) & SDL_WINDOW_FULLSCREEN) != 0;
  if (isFullscreen != state.settings.fullscreen) {
    cancelHold(state.handle);
  }

  if (!state.settings.fullscreen) {
    if (!SDL_SetWindowFullscreen(state.handle, false)) {
      logError("SDL_SetWindowFullscreen");
    }
    return;
  }

  // nullptrは解像度を維持
  if (!SDL_SetWindowFullscreenMode(state.handle, nullptr)) {
    logError("SDL_SetWindowFullscreenMode");
    return;
  }

  if (!SDL_SetWindowFullscreen(state.handle, true)) {
    logError("SDL_SetWindowFullscreen");
  }
}

// 全画面からの復帰用
void rememberWindowedRect(WindowState &state) {
  WindowSettings &settings = state.settings;
  settings.width = readWidth(state);
  settings.height = readHeight(state);
  settings.x = readX(state);
  settings.y = readY(state);
}

void restoreWindowedRect(WindowState &state) {
  const WindowSettings &settings = state.settings;
  SDL_SetWindowSize(state.handle, settings.width, settings.height);
  // OSとSDL3の補正後の値
  const OsWindowState after = readOsWindowState(state);
  const DesktopOrigin origin = readDesktopOrigin();
  SDL_SetWindowPosition(state.handle, toSdlX(settings.x, after.width, origin),
                        toSdlY(settings.y, after.height, origin));
}

void applyResizeMode(WindowState &state) {
  if (state.renderer == nullptr) {
    return;
  }

  if (state.settings.resizeMode == Resize::scale) {
    // 拡大と黒帯はSDL3
    if (!SDL_SetRenderLogicalPresentation(state.renderer, state.gameWidth,
                                          state.gameHeight,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
      logError("SDL_SetRenderLogicalPresentation");
    }
    return;
  }

  if (!SDL_SetRenderLogicalPresentation(state.renderer, 0, 0,
                                        SDL_LOGICAL_PRESENTATION_DISABLED)) {
    logError("SDL_SetRenderLogicalPresentation");
  }
}

void closeWindow(WindowState &state) {
  cancelHold(state.handle);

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
  std::erase(openWindows(), &state);

  releaseWindowKeys(state.owner); // 閉じる前に限る

  // falseなら再生継続
  if (state.settings.quitOnClose) {
    stopWindowAudio(state.owner);
  }

  state.textures.clear(); // 実体はrendererと同時に破棄
  if (state.renderer != nullptr) {
    SDL_DestroyRenderer(state.renderer);
    state.renderer = nullptr;
  }

  SDL_DestroyWindow(state.handle);
  state.handle = nullptr;
  state.held = false;
}

// 中心位置の維持
template <typename F> void resizeKeepingCenter(WindowState &state, F &&resize) {
  const DesktopOrigin origin = readDesktopOrigin();
  const OsWindowState before = readOsWindowState(state);
  const int centerX = toTellerX(before.x, before.width, origin);
  const int centerY = toTellerY(before.y, before.height, origin);
  resize();
  // OSとSDL3の補正後の値
  const OsWindowState after = readOsWindowState(state);
  setOsWindowPosition(state, toSdlX(centerX, after.width, origin),
                      toSdlY(centerY, after.height, origin));
}

void applyWidth(WindowState &state, int px) {
  WindowSettings &settings = state.settings;
  settings.width = px;
  const bool keepsRatio = settings.aspectRatio > 0.0;
  if (keepsRatio) {
    settings.height = heightForWidth(settings.aspectRatio, px);
  }
  if (holdsSettings(state)) {
    return;
  }
  resizeKeepingCenter(state, [&] {
    // 手動リサイズの反映
    const int height = keepsRatio ? settings.height : readHeight(state);
    setOsWindowSize(state, px, height);
  });
}

void applyHeight(WindowState &state, int px) {
  WindowSettings &settings = state.settings;
  settings.height = px;
  const bool keepsRatio = settings.aspectRatio > 0.0;
  if (keepsRatio) {
    settings.width = widthForHeight(settings.aspectRatio, px);
  }
  if (holdsSettings(state)) {
    return;
  }
  resizeKeepingCenter(state, [&] {
    const int width = keepsRatio ? settings.width : readWidth(state);
    setOsWindowSize(state, width, px);
  });
}

// 現在の大きさもSDL3が補正
template <typename F> void applySizeLimit(WindowState &state, F &&setOnOs) {
  if (holdsSettings(state)) {
    constrainSize(state.settings, state.settings.width, state.settings.height);
    if (state.handle != nullptr) {
      setOnOs(); // 全画面中は対象外
    }
    return;
  }
  if (state.gathersMoves) {
    // OSへの反映はrestoreOsLimits()
    state.gatheredLimits = true;
    resizeKeepingCenter(state, [&] {
      setOsWindowSize(state, state.gatheredArea.w, state.gatheredArea.h);
    });
    return;
  }
  resizeKeepingCenter(state, setOnOs);
}

void applyMinimumSize(WindowState &state) {
  WindowSettings &settings = state.settings;
  applySizeLimit(state, [&] {
    if (!SDL_SetWindowMinimumSize(state.handle, settings.minWidth,
                                  settings.minHeight)) {
      logError("SDL_SetWindowMinimumSize");
    }
  });
}

void applyMaximumSize(WindowState &state) {
  WindowSettings &settings = state.settings;
  applySizeLimit(state, [&] {
    if (!SDL_SetWindowMaximumSize(state.handle, settings.maxWidth,
                                  settings.maxHeight)) {
      logError("SDL_SetWindowMaximumSize");
    }
  });
}

void applyAspectRatioSetting(WindowState &state) {
  WindowSettings &settings = state.settings;
  applySizeLimit(state, [&] {
    // 同じ値で比率を固定
    const float aspect = static_cast<float>(settings.aspectRatio);
    if (!SDL_SetWindowAspectRatio(state.handle, aspect, aspect)) {
      logError("SDL_SetWindowAspectRatio");
    }
  });
}

// 移動前に限る(SDL3による大きさの補正の防止)
void releaseOsLimits(const WindowState &state) {
  SDL_SetWindowMinimumSize(state.handle, 0, 0);
  SDL_SetWindowMaximumSize(state.handle, 0, 0);
  SDL_SetWindowAspectRatio(state.handle, 0.0f, 0.0f);
}

// 移動後に限る(SDL3による大きさの補正の防止)
void restoreOsLimits(WindowState &state) {
  applyMinimumSize(state);
  applyMaximumSize(state);
  applyAspectRatioSetting(state);
}

// ゲームの遅れと音の途切れの防止
bool canWaitForRefresh(const WindowState &state) {
  // 待機と描画が1周期に収まる上限
  constexpr int maxFps = 100;
  if (clockFps() > maxFps) {
    return false;
  }

  const SDL_DisplayMode *mode =
      SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(state.handle));
  if (mode == nullptr) {
    return false;
  }
  constexpr double tolerance = 1.01; // 59.94Hzの許容
  return static_cast<double>(clockFps()) <=
         static_cast<double>(mode->refresh_rate) * tolerance;
}

bool hasPosition(const WindowState &state, const SDL_Rect &area) {
  const OsWindowState now = readOsWindowState(state);
  return now.x == area.x && now.y == area.y;
}

bool hasSize(const WindowState &state, const SDL_Rect &area) {
  const OsWindowState now = readOsWindowState(state);
  return now.width == area.w && now.height == area.h;
}

void moveTo(const WindowState &state, const SDL_Rect &area) {
  if (!moveWindow(state.handle, area)) {
    logError("moveWindow");
  }
}

// 0は制限解除(以下5つ)
void applyMinWidth(WindowState &state, int px) {
  state.settings.minWidth = px;
  applyMinimumSize(state);
}

void applyMinHeight(WindowState &state, int px) {
  state.settings.minHeight = px;
  applyMinimumSize(state);
}

void applyMaxWidth(WindowState &state, int px) {
  state.settings.maxWidth = px;
  applyMaximumSize(state);
}

void applyMaxHeight(WindowState &state, int px) {
  state.settings.maxHeight = px;
  applyMaximumSize(state);
}

void applyAspectRatio(WindowState &state, double ratio) {
  state.settings.aspectRatio = ratio;
  applyAspectRatioSetting(state);
}

void applyX(WindowState &state, int px) {
  state.settings.x = px;
  if (holdsSettings(state)) {
    return;
  }
  const OsWindowState now = readOsWindowState(state);
  setOsWindowPosition(state, toSdlX(px, now.width, readDesktopOrigin()), now.y);
}

void applyY(WindowState &state, int px) {
  state.settings.y = px;
  if (holdsSettings(state)) {
    return;
  }
  const OsWindowState now = readOsWindowState(state);
  setOsWindowPosition(state, now.x,
                      toSdlY(px, now.height, readDesktopOrigin()));
}

void applyScreenWidth(WindowState &state, int px) {
  state.gameWidth = px;
  applyResizeMode(state);
}

void applyScreenHeight(WindowState &state, int px) {
  state.gameHeight = px;
  applyResizeMode(state);
}

bool canSmooth(const WindowState &state) {
  if (state.handle != nullptr) {
    return true;
  }
#ifndef NDEBUG
  static bool warned = false;
  if (!warned) {
    warned = true;
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                "Teller::Window: smooth() needs open()");
  }
#endif
  return false;
}

Transition::Handlers makeHandlers(WindowState &state,
                                  int (*read)(const WindowState &),
                                  void (*apply)(WindowState &, int)) {
  return {
      .read = [&state, read] { return static_cast<double>(read(state)); },
      .apply =
          [&state, apply](double value) {
            apply(state, static_cast<int>(std::lround(value)));
          },
      .canSmooth = [&state] { return canSmooth(state); },
  };
}

Transition::Handlers makeRealHandlers(WindowState &state,
                                      double (*read)(const WindowState &),
                                      void (*apply)(WindowState &, double)) {
  return {
      .read = [&state, read] { return read(state); },
      .apply = [&state, apply](double value) { apply(state, value); },
      .canSmooth = [&state] { return canSmooth(state); },
  };
}

// 掴まれている間は停止
Transition::Handlers pausedWhileHeld(const WindowState &state,
                                     Transition::Handlers handlers) {
  handlers.isPaused = [&state] { return state.held; };
  return handlers;
}

Transition::Handlers makeColorHandlers(WindowState &state) {
  Transition::Handlers handlers =
      makeRealHandlers(state, readBackgroundColor, applyBackgroundColor);
  handlers.mix = mixRgb;
  return handlers;
}

// 失敗も記録(再試行なし)
SDL_Texture *textureOf(WindowState &state, const ImageData &image) {
  if (const auto found = state.textures.find(&image);
      found != state.textures.end()) {
    return found->second;
  }
  SDL_Texture *texture =
      SDL_CreateTextureFromSurface(state.renderer, image.surface);
  if (texture == nullptr) {
    logError("SDL_CreateTextureFromSurface");
  } else {
    // ドット絵のぼけ防止
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);

    // アルファなし画像の透過用
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
  }
  state.textures.emplace(&image, texture);
  return texture;
}

double snapToPixel(double value) { return std::floor(value + 0.5); }

// 画面中央のSDL3座標
void renderImage(WindowState &state, const ImageToRender &image, double centerX,
                 double centerY) {
  const DrawnImageState &drawn = *image.drawn;
  const ImageLook &look = image.look;
  if (!drawn.visible) {
    return;
  }
  SDL_Texture *texture = textureOf(state, currentFrame(drawn));
  if (texture == nullptr) {
    return;
  }

  const AnchorRatio ratio = anchorRatio(drawn.anchor);

  // 移動中の伸縮防止
  const double width = snapToPixel(scaledWidth(drawn, look));
  const double height = snapToPixel(scaledHeight(drawn, look));
  if (width <= 0.0 || height <= 0.0) {
    return;
  }

  const double left = snapToPixel(centerX + look.x - ratio.x * width);
  const double top = snapToPixel(centerY - look.y - ratio.y * height);
  const SDL_FRect destination{static_cast<float>(left), static_cast<float>(top),
                              static_cast<float>(width),
                              static_cast<float>(height)};

  // destinationの左上が原点
  const SDL_FPoint pivot{static_cast<float>(ratio.x * width),
                         static_cast<float>(ratio.y * height)};

  int flip = SDL_FLIP_NONE;
  if (drawn.flipX) {
    flip |= SDL_FLIP_HORIZONTAL;
  }
  if (drawn.flipY) {
    flip |= SDL_FLIP_VERTICAL;
  }

  // 共有テクスチャの再設定
  const double opacity = std::clamp(look.opacity, 0.0, 100.0);
  SDL_SetTextureAlphaModFloat(texture, static_cast<float>(opacity / 100.0));

  // 度(時計回りが正)
  SDL_RenderTextureRotated(state.renderer, texture, nullptr, &destination,
                           look.rotation, &pivot,
                           static_cast<SDL_FlipMode>(flip));
}

void renderText(WindowState &state, const TextToRender &text, double centerX,
                double centerY) {
  for (const GlyphQuad &quad : glyphQuads(text, centerX, centerY)) {
    if (quad.width <= 0.0f || quad.height <= 0.0f) {
      continue;
    }
    SDL_Texture *texture = textureOf(state, *quad.image);
    if (texture == nullptr) {
      continue;
    }
    // 共有テクスチャの再設定
    SDL_SetTextureColorMod(texture, static_cast<Uint8>(quad.rgb >> 16),
                           static_cast<Uint8>(quad.rgb >> 8),
                           static_cast<Uint8>(quad.rgb));
    SDL_SetTextureAlphaMod(texture, quad.alpha);
    const SDL_FRect destination{quad.left, quad.top, quad.width, quad.height};
    SDL_RenderTexture(state.renderer, texture, nullptr, &destination);
  }
}

WindowState *findState(SDL_WindowID id) {
  SDL_Window *handle = SDL_GetWindowFromID(id);
  if (handle == nullptr) {
    return nullptr;
  }
  return static_cast<WindowState *>(SDL_GetPointerProperty(
      SDL_GetWindowProperties(handle), statePropertyName, nullptr));
}
} // namespace

WindowState::WindowState()
    : widthTransition(pausedWhileHeld(
          *this, makeHandlers(*this, currentWidth, applyWidth))),
      heightTransition(pausedWhileHeld(
          *this, makeHandlers(*this, currentHeight, applyHeight))),
      xTransition(
          pausedWhileHeld(*this, makeHandlers(*this, currentX, applyX))),
      yTransition(
          pausedWhileHeld(*this, makeHandlers(*this, currentY, applyY))),
      screenWidthTransition(
          makeHandlers(*this, readScreenWidth, applyScreenWidth)),
      screenHeightTransition(
          makeHandlers(*this, readScreenHeight, applyScreenHeight)),
      minWidthTransition(pausedWhileHeld(
          *this, makeHandlers(*this, readMinWidth, applyMinWidth))),
      minHeightTransition(pausedWhileHeld(
          *this, makeHandlers(*this, readMinHeight, applyMinHeight))),
      maxWidthTransition(pausedWhileHeld(
          *this, makeHandlers(*this, readMaxWidth, applyMaxWidth))),
      maxHeightTransition(pausedWhileHeld(
          *this, makeHandlers(*this, readMaxHeight, applyMaxHeight))),
      aspectRatioTransition(pausedWhileHeld(
          *this, makeRealHandlers(*this, readAspectRatio, applyAspectRatio))),
      backgroundColorTransition(makeColorHandlers(*this)),
      ignoredTransition({
          .read = [] { return 0.0; },
          .apply = [](double) {},
          .canSmooth = [] { return false; },
      }) {}

void WindowState::render(double alpha) {
  if (renderer == nullptr) {
    return;
  }

  int screenWidth = gameWidth;
  int screenHeight = gameHeight;
  Color background = settings.backgroundColor;
  if (hasPrevious) {
    screenWidth = static_cast<int>(
        std::lround(interpolate(previousGameWidth, gameWidth, alpha)));
    screenHeight = static_cast<int>(
        std::lround(interpolate(previousGameHeight, gameHeight, alpha)));
    const double rgb =
        mixRgb(static_cast<double>(ColorAccess::toRgb(previousBackgroundColor)),
               static_cast<double>(ColorAccess::toRgb(background)), alpha);
    background = ColorAccess::fromRgb(static_cast<std::uint32_t>(rgb));
  }

  if (settings.resizeMode == Resize::scale) {
    if (!SDL_SetRenderLogicalPresentation(renderer, screenWidth, screenHeight,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
      logError("SDL_SetRenderLogicalPresentation");
    }
  } else {
    SDL_GetCurrentRenderOutputSize(renderer, &screenWidth, &screenHeight);
  }

  // 黒帯を含む
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
  SDL_RenderClear(renderer);

  SDL_SetRenderDrawColor(renderer, background.r(), background.g(),
                         background.b(), SDL_ALPHA_OPAQUE);
  const SDL_FRect screen{0.0f, 0.0f, static_cast<float>(screenWidth),
                         static_cast<float>(screenHeight)};
  SDL_RenderFillRect(renderer, &screen);

  const double centerX = screenWidth / 2.0;
  const double centerY = screenHeight / 2.0;
  for (const LayerState *layer : allLayers()) { // 奥から手前の順
    if (layer->window != owner) {
      continue;
    }
    for (const ItemToRender &item : drawingOrder(*layer, alpha)) {
      if (const ImageToRender *image = std::get_if<ImageToRender>(&item.item)) {
        renderImage(*this, *image, centerX, centerY);
      } else {
        renderText(*this, std::get<TextToRender>(item.item), centerX, centerY);
      }
    }
  }

  SDL_RenderPresent(renderer);
}

void WindowState::rememberValues() {
  previousGameWidth = gameWidth;
  previousGameHeight = gameHeight;
  previousBackgroundColor = settings.backgroundColor;
  hasPrevious = true;
}

void WindowState::onImageReleased(const ImageData *image) {
  const auto found = textures.find(image);
  if (found == textures.end()) {
    return;
  }
  if (found->second != nullptr) {
    SDL_DestroyTexture(found->second);
  }
  textures.erase(found);
}

void updateHeldWindows() {
  for (WindowState *state : openWindows()) {
    state->held = readOsHeld(*state);
  }
}

void gatherWindowMoves() {
  for (WindowState *state : openWindows()) {
    if (state->held) {
      continue;
    }
    // 最大化中と最小化中はSDL3の処理
    constexpr SDL_WindowFlags excluded =
        SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED;
    if (holdsSettings(*state) ||
        (SDL_GetWindowFlags(state->handle) & excluded) != 0) {
      continue;
    }
    const OsWindowState now = readOsWindowState(*state);
    state->gatheredArea = {now.x, now.y, now.width, now.height};
    state->gatheredLimits = false;
    state->gathersMoves = true;
  }
}

void applyWindowMoves() {
  bool waited = false; // 待機は全ウインドウで1回
  for (WindowState *state : openWindows()) {
    if (!state->gathersMoves) {
      continue;
    }
    state->gathersMoves = false;
    if (state->gatheredLimits) {
      releaseOsLimits(*state);
    }

    const SDL_Rect &area = state->gatheredArea;
    const bool resized = !hasSize(*state, area);
    if (resized) {
      if (!waited && canWaitForRefresh(*state)) {
        waitForScreenRefresh();
        waited = true;
      }
      moveTo(*state, area);
    } else if (!hasPosition(*state, area)) {
      SDL_SetWindowPosition(state->handle, area.x, area.y);
    }

    if (state->gatheredLimits) {
      restoreOsLimits(*state);
      // SDL3による縦横比の丸め誤差の補正
      if (!hasSize(*state, area)) {
        moveTo(*state, area);
      }
    }

    if (resized) {
      state->render(0.0); // 表示中の絵の再描画
    }
  }
}

void processEvents(bool runsWhileHeld) {
  if (SDL_WasInit(SDL_INIT_EVENTS) == 0) { // open()前
    return;
  }

  pumpEvents(runsWhileHeld);
  SDL_Event event;
  while (takeEvent(event)) {
    if (deliverLogEvent(event)) { // Logのウインドウ
      continue;
    }
    switch (event.type) {
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: {
      if (WindowState *state = findState(event.window.windowID)) {
        closeWindow(*state);
        if (state->settings.quitOnClose) {
          requestQuit();
        }
      }
      break;
    }
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
      if (event.key.repeat) {
        break;
      }
      WindowState *state = findState(event.key.windowID);
      if (state == nullptr) {
        break;
      }
      receiveKey(state->owner, event.key.scancode, event.key.down);
      break;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST: {
      // 解放の通知の漏れ対策
      if (WindowState *state = findState(event.window.windowID)) {
        releaseWindowKeys(state->owner);
      }
      break;
    }
    default: {
      break;
    }
    }
  }
}

int wrapScreenWidth(const Window &window) {
  const WindowState &state = WindowAccess::stateOf(window);
  if (state.settings.resizeMode == Resize::scale) {
    return static_cast<int>(state.screenWidthTransition.destination());
  }

  int width = 0;
  int height = 0;
  if (state.renderer != nullptr &&
      SDL_GetCurrentRenderOutputSize(state.renderer, &width, &height)) {
    return width;
  }
  return state.settings.width; // 開いた時点の大きさ
}
} // namespace Teller::Internal

namespace Teller {
Window::Window() : Window(Internal::defaultTitle) {}

Window::Window(std::string_view title)
    : Window(title, Internal::defaultWidth, Internal::defaultHeight) {}

// SDL3はログのみ可(初期化順対策)
Window::Window(std::string_view title, Pixels width, Pixels height)
    : state_(std::make_unique<Internal::WindowState>()) {
  const std::optional<int> checkedWidth = Internal::intPx(width);
  const std::optional<int> checkedHeight = Internal::intPx(height);
  int widthPx = Internal::defaultWidth;
  int heightPx = Internal::defaultHeight;
  if (!checkedWidth || !checkedHeight) {
#ifndef NDEBUG
    static bool warned = false;
    if (!warned) {
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                  "Teller::Window: size %g x %g is invalid", width.value(),
                  height.value());
    }
#endif
  } else if (*checkedWidth <= 0 || *checkedHeight <= 0) {
#ifndef NDEBUG
    static bool warned = false;
    if (!warned) {
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                  "Teller::Window: size %g x %g needs 1 or more", width.value(),
                  height.value());
    }
#endif
  } else {
    widthPx = *checkedWidth;
    heightPx = *checkedHeight;
  }

  Internal::WindowSettings &settings = state_->settings;
  settings.title = title;
  settings.width = widthPx;
  settings.height = heightPx;
  state_->gameWidth = widthPx;
  state_->gameHeight = heightPx;
  state_->owner = this;
}

Window::~Window() {
  if (state_->handle != nullptr) {
    Internal::closeWindow(*state_);
  }
  SDL_DestroySurface(state_->icon);
  // 破棄後の参照防止
  Internal::disconnectLayers(this);
  Internal::disconnectInputs(this);
  Internal::disconnectChannels(this);
  Internal::disconnectLogs(this);
  if (state_->videoInitialized) {
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
  }
}

void Window::open() {
  if (state_->handle != nullptr) {
    return;
  }

  // ウインドウの応答停止の防止
  Internal::requireLoopCtrl("Teller::Window: open()");

  const Internal::WindowSettings &settings = state_->settings;

  if (!Internal::ensureVideo(*state_)) {
    return;
  }

  const Internal::DesktopOrigin origin = Internal::readDesktopOrigin();

  // 設定途中の表示防止
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING,
                        settings.title.c_str());
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER,
                        settings.width);
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER,
                        settings.height);
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER,
                        Internal::toSdlX(settings.x, settings.width, origin));
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER,
                        Internal::toSdlY(settings.y, settings.height, origin));
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN,
                         settings.resizable);
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_BORDERLESS_BOOLEAN,
                         !settings.bordered);
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_ALWAYS_ON_TOP_BOOLEAN,
                         settings.alwaysOnTop);
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, true);
  state_->handle = SDL_CreateWindowWithProperties(props);
  SDL_DestroyProperties(props);

  if (state_->handle == nullptr) {
    Internal::logError("SDL_CreateWindowWithProperties");
    return;
  }

  SDL_SetPointerProperty(SDL_GetWindowProperties(state_->handle),
                         Internal::statePropertyName, state_.get());

  if (state_->icon != nullptr &&
      !SDL_SetWindowIcon(state_->handle, state_->icon)) {
    Internal::logError("SDL_SetWindowIcon");
  }

  state_->renderer = SDL_CreateRenderer(state_->handle, nullptr);
  if (state_->renderer == nullptr) {
    Internal::logError("SDL_CreateRenderer");
  }
  Internal::applyResizeMode(*state_);

  state_->hasPrevious = false; // 再開時の補間防止
  Internal::addDrawTarget(*state_);
  Internal::openWindows().push_back(state_.get());

  if (settings.minWidth > 0 || settings.minHeight > 0) {
    Internal::applyMinimumSize(*state_);
  }
  if (settings.maxWidth > 0 || settings.maxHeight > 0) {
    Internal::applyMaximumSize(*state_);
  }
  if (settings.aspectRatio > 0.0) {
    Internal::applyAspectRatioSetting(*state_);
  }

  if (settings.fullscreen) {
    Internal::applyFullscreen(*state_);
  }

  SDL_ShowWindow(state_->handle);
}

void Window::close() {
  if (state_->handle == nullptr) {
    return;
  }
  // 再度のopen()用にSDLは維持
  Internal::closeWindow(*state_);
}

bool Window::isOpen() const { return state_->handle != nullptr; }

std::string Window::getTitle() const { return state_->settings.title; }

void Window::setTitle(std::string_view title) {
  state_->settings.title = title;
  if (state_->handle != nullptr) {
    SDL_SetWindowTitle(state_->handle, state_->settings.title.c_str());
  }
}

void Window::setIcon(AssetPath path) {
  const std::filesystem::path sourceDirectory =
      Internal::toPath(path.location().file_name()).parent_path();
  std::string resolved;
  SDL_IOStream *stream =
      Internal::openAsset(path.embedded(), Internal::toPath(path.path()),
                          sourceDirectory, resolved);

  SDL_Surface *icon =
      stream == nullptr ? nullptr : SDL_LoadPNG_IO(stream, true);
  if (icon == nullptr) {
    Internal::warnLoadFailed("Teller::Window", resolved, SDL_GetError());
    return;
  }

  SDL_DestroySurface(state_->icon);
  state_->icon = icon;

  if (state_->handle != nullptr && !SDL_SetWindowIcon(state_->handle, icon)) {
    Internal::logError("SDL_SetWindowIcon");
  }
}

int Window::getWidth() const { return Internal::currentWidth(*state_); }

int Window::getHeight() const { return Internal::currentHeight(*state_); }

Change Window::setWidth(Pixels width) {
  const std::optional<int> px = Internal::intPx(width);
  if (!px) {
    static bool warned = false;
    Internal::warnNotInt(warned, "setWidth", width.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  if (*px <= 0) {
    static bool warned = false;
    Internal::warnNotPositive(warned, "setWidth", width.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  const int limited = Internal::clampToLimits(*px, state_->settings.minWidth,
                                              state_->settings.maxWidth);
  if (limited != *px) {
    static bool warned = false;
    Internal::warnOutsideLimits(warned, "setWidth", *px);
  }
  return Change(state_->widthTransition, limited);
}

Change Window::setHeight(Pixels height) {
  const std::optional<int> px = Internal::intPx(height);
  if (!px) {
    static bool warned = false;
    Internal::warnNotInt(warned, "setHeight", height.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  if (*px <= 0) {
    static bool warned = false;
    Internal::warnNotPositive(warned, "setHeight", height.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  const int limited = Internal::clampToLimits(*px, state_->settings.minHeight,
                                              state_->settings.maxHeight);
  if (limited != *px) {
    static bool warned = false;
    Internal::warnOutsideLimits(warned, "setHeight", *px);
  }
  return Change(state_->heightTransition, limited);
}

int Window::getMinWidth() const { return state_->settings.minWidth; }

int Window::getMinHeight() const { return state_->settings.minHeight; }

int Window::getMaxWidth() const { return state_->settings.maxWidth; }

int Window::getMaxHeight() const { return state_->settings.maxHeight; }

Change Window::setMinWidth(Pixels width) {
  static bool unusableWarned = false;
  static bool crossedWarned = false;
  const std::optional<int> px =
      Internal::checkLimitPx(width, true, state_->settings.maxWidth,
                             "setMinWidth", unusableWarned, crossedWarned);
  if (!px) {
    return Change(state_->ignoredTransition, 0.0);
  }
  return Change(state_->minWidthTransition, *px);
}

Change Window::setMinHeight(Pixels height) {
  static bool unusableWarned = false;
  static bool crossedWarned = false;
  const std::optional<int> px =
      Internal::checkLimitPx(height, true, state_->settings.maxHeight,
                             "setMinHeight", unusableWarned, crossedWarned);
  if (!px) {
    return Change(state_->ignoredTransition, 0.0);
  }
  return Change(state_->minHeightTransition, *px);
}

Change Window::setMaxWidth(Pixels width) {
  static bool unusableWarned = false;
  static bool crossedWarned = false;
  const std::optional<int> px =
      Internal::checkLimitPx(width, false, state_->settings.minWidth,
                             "setMaxWidth", unusableWarned, crossedWarned);
  if (!px) {
    return Change(state_->ignoredTransition, 0.0);
  }
  return Change(state_->maxWidthTransition, *px);
}

Change Window::setMaxHeight(Pixels height) {
  static bool unusableWarned = false;
  static bool crossedWarned = false;
  const std::optional<int> px =
      Internal::checkLimitPx(height, false, state_->settings.minHeight,
                             "setMaxHeight", unusableWarned, crossedWarned);
  if (!px) {
    return Change(state_->ignoredTransition, 0.0);
  }
  return Change(state_->maxHeightTransition, *px);
}

void Window::setMinWidth(NoLimit) { state_->minWidthTransition.setNow(0.0); }

void Window::setMinHeight(NoLimit) { state_->minHeightTransition.setNow(0.0); }

void Window::setMaxWidth(NoLimit) { state_->maxWidthTransition.setNow(0.0); }

void Window::setMaxHeight(NoLimit) { state_->maxHeightTransition.setNow(0.0); }

double Window::getAspectRatio() const { return state_->settings.aspectRatio; }

Change Window::setAspectRatio(int width, int height) {
  if (width <= 0 || height <= 0) {
#ifndef NDEBUG
    static bool warned = false;
    if (!warned) {
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                  "Teller::Window: setAspectRatio(%d, %d) needs 1 or more",
                  width, height);
    }
#endif
    return Change(state_->ignoredTransition, 0.0);
  }
  return Change(state_->aspectRatioTransition,
                static_cast<double>(width) / static_cast<double>(height));
}

void Window::setAspectRatio(NoLimit) {
  state_->aspectRatioTransition.setNow(0.0);
}

Color Window::getBackgroundColor() const {
  return state_->settings.backgroundColor;
}

Change Window::setBackgroundColor(Color color) {
  return Change(state_->backgroundColorTransition,
                static_cast<double>(Internal::ColorAccess::toRgb(color)));
}

int Window::getScreenWidth() const {
  if (state_->settings.resizeMode == Resize::scale) {
    return state_->gameWidth;
  }
  // open()前の取得用
  if (!Internal::ensureVideo(*state_)) {
    return 0;
  }
  return Internal::readMainDisplayBounds().w;
}

int Window::getScreenHeight() const {
  if (state_->settings.resizeMode == Resize::scale) {
    return state_->gameHeight;
  }
  if (!Internal::ensureVideo(*state_)) {
    return 0;
  }
  return Internal::readMainDisplayBounds().h;
}

Change Window::setScreenWidth(Pixels width) {
  if (state_->settings.resizeMode == Resize::expand) {
    static bool warned = false;
    Internal::warnIgnoredInExpand(warned, "setScreenWidth");
    return Change(state_->ignoredTransition, 0.0);
  }
  const std::optional<int> px = Internal::intPx(width);
  if (!px) {
    static bool warned = false;
    Internal::warnNotInt(warned, "setScreenWidth", width.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  if (*px <= 0) {
    static bool warned = false;
    Internal::warnNotPositive(warned, "setScreenWidth", width.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  return Change(state_->screenWidthTransition, *px);
}

Change Window::setScreenHeight(Pixels height) {
  if (state_->settings.resizeMode == Resize::expand) {
    static bool warned = false;
    Internal::warnIgnoredInExpand(warned, "setScreenHeight");
    return Change(state_->ignoredTransition, 0.0);
  }
  const std::optional<int> px = Internal::intPx(height);
  if (!px) {
    static bool warned = false;
    Internal::warnNotInt(warned, "setScreenHeight", height.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  if (*px <= 0) {
    static bool warned = false;
    Internal::warnNotPositive(warned, "setScreenHeight", height.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  return Change(state_->screenHeightTransition, *px);
}

int Window::getX() const { return Internal::currentX(*state_); }

int Window::getY() const { return Internal::currentY(*state_); }

Change Window::setX(Pixels x) {
  const std::optional<int> px = Internal::intPx(x);
  if (!px) {
    static bool warned = false;
    Internal::warnNotInt(warned, "setX", x.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  return Change(state_->xTransition, *px);
}

Change Window::setY(Pixels y) {
  const std::optional<int> px = Internal::intPx(y);
  if (!px) {
    static bool warned = false;
    Internal::warnNotInt(warned, "setY", y.value());
    return Change(state_->ignoredTransition, 0.0);
  }
  return Change(state_->yTransition, *px);
}

bool Window::isResizable() const { return state_->settings.resizable; }

void Window::setResizable(bool resizable) {
  state_->settings.resizable = resizable;
  if (state_->handle != nullptr &&
      !SDL_SetWindowResizable(state_->handle, resizable)) {
    Internal::logError("SDL_SetWindowResizable");
  }
}

Resize Window::getResizeMode() const { return state_->settings.resizeMode; }

void Window::setResizeMode(Resize mode) {
  state_->settings.resizeMode = mode;
  Internal::applyResizeMode(*state_);
}

bool Window::isBordered() const { return state_->settings.bordered; }

void Window::setBordered(bool bordered) {
  state_->settings.bordered = bordered;
  if (state_->handle != nullptr &&
      !SDL_SetWindowBordered(state_->handle, bordered)) {
    Internal::logError("SDL_SetWindowBordered");
  }
}

bool Window::isFullscreen() const { return state_->settings.fullscreen; }

void Window::setFullscreen(bool fullscreen) {
  Internal::WindowState &state = *state_;
  if (state.handle == nullptr) {
    state.settings.fullscreen = fullscreen;
    return;
  }

  const bool wasFullscreen = state.settings.fullscreen;
  if (!wasFullscreen && fullscreen) {
    Internal::rememberWindowedRect(state);
  }
  state.settings.fullscreen = fullscreen;
  if (wasFullscreen != fullscreen) {
    Internal::presentBlack(state);
  }
  Internal::applyFullscreen(state);
  if (wasFullscreen && !fullscreen) {
    Internal::restoreWindowedRect(state);
  }
}

bool Window::isAlwaysOnTop() const { return state_->settings.alwaysOnTop; }

void Window::setAlwaysOnTop(bool alwaysOnTop) {
  state_->settings.alwaysOnTop = alwaysOnTop;
  if (state_->handle != nullptr &&
      !SDL_SetWindowAlwaysOnTop(state_->handle, alwaysOnTop)) {
    Internal::logError("SDL_SetWindowAlwaysOnTop");
  }
}

bool Window::isQuitOnClose() const { return state_->settings.quitOnClose; }

void Window::setQuitOnClose(bool quit) { state_->settings.quitOnClose = quit; }
} // namespace Teller
