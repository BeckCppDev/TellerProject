#pragma once

#include <Teller/Units/Color.hpp>
#include <Teller/Window/Window.hpp>

#include <Graphics/DrawBus.hpp>
#include <Smooth/Transition.hpp>

#include <SDL3/SDL.h>

#include <string>
#include <unordered_map>

namespace Teller::Internal {
// 設定値(open()前の分はopen()で反映)
// 全画面中の位置と大きさは復帰時に反映
struct WindowSettings {
  std::string title;
  int width = 0;
  int height = 0;

  // ウインドウ中心(Tellerの座標)
  int x = 0;
  int y = 0;

  // 0は制限なし
  int minWidth = 0;
  int minHeight = 0;
  int maxWidth = 0;
  int maxHeight = 0;

  double aspectRatio = 0.0; // 幅÷高さ(固定なしなら0)

  bool resizable = false;
  Resize resizeMode = Resize::scale;
  Color backgroundColor = Color::black; // 黒帯は対象外
  bool bordered = true;
  bool fullscreen = false;
  bool alwaysOnTop = false;
  bool quitOnClose = true;
};

// 開いている間はDrawTargetに登録
struct WindowState final : DrawTarget {
  WindowState();

  void render(double alpha) override;
  void rememberValues() override;
  void onImageReleased(const ImageData *image) override;

  WindowSettings settings;
  SDL_Window *handle = nullptr;
  SDL_Renderer *renderer = nullptr;

  // 初回描画時に作成
  std::unordered_map<const ImageData *, SDL_Texture *> textures;

  SDL_Surface *icon = nullptr; // 再度のopen()用
  const Window *owner = nullptr;

  // expand中も維持
  int gameWidth = 0;
  int gameHeight = 0;

  // 前の周期の値
  bool hasPrevious = false; // 開いた周期はfalse
  int previousGameWidth = 0;
  int previousGameHeight = 0;
  Color previousBackgroundColor = Color::black;

  bool videoInitialized = false;

  bool held = false; // 掴まれている間はtrue

  // advanceTransitions()中の移動の保留
  bool gathersMoves = false;
  SDL_Rect gatheredArea{};     // 保留中の移動先(SDL3の座標)
  bool gatheredLimits = false; // 最小・最大の大きさと縦横比の変更の有無

  Transition widthTransition;
  Transition heightTransition;
  Transition xTransition;
  Transition yTransition;
  Transition screenWidthTransition;
  Transition screenHeightTransition;
  Transition minWidthTransition;
  Transition minHeightTransition;
  Transition maxWidthTransition;
  Transition maxHeightTransition;
  Transition aspectRatioTransition;
  Transition backgroundColorTransition; // 0xRRGGBB

  // 無効な値の戻り値用
  Transition ignoredTransition;
};

struct WindowAccess {
  [[nodiscard]] static const WindowState &stateOf(const Window &window) {
    return *window.state_;
  }
};

// LoopCtrl::update()専用
void processEvents(bool runsWhileHeld);

// 1周期に1回(LoopCtrl::update()専用)
void updateHeldWindows();

// advanceTransitions()の直前と直後(LoopCtrl::update()専用)
void gatherWindowMoves();
void applyWindowMoves();

// 折り返し幅
// scale: .smooth()の目標値 / expand: 現在の表示幅
[[nodiscard]] int wrapScreenWidth(const Window &window);
} // namespace Teller::Internal
