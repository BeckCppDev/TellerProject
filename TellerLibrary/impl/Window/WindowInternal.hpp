#pragma once

#include <Teller/Window/Window.hpp>
#include <Teller/Units/Color.hpp>

#include <Graphics/DrawBus.hpp>
#include <Smooth/Transition.hpp>

#include <SDL3/SDL.h>

#include <string>
#include <unordered_map>

namespace Teller::Internal
{
  // セッターで決めた値
  // open()の前に決めた値は、open()でまとめてウインドウに反映する
  // 全画面の間に決めた位置と大きさは、ウインドウに戻したときに反映する
  struct WindowSettings
  {
    std::string title;
    int width = 0;
    int height = 0;

    // Tellerの座標でのウインドウの中心
    int x = 0;
    int y = 0;

    // 0は制限なしで、SDL3の関数にもそのまま渡せる
    int minWidth = 0;
    int minHeight = 0;
    int maxWidth = 0;
    int maxHeight = 0;

    // 幅÷高さで、0は固定しない
    double aspectRatio = 0.0;

    bool resizable = false;
    Resize resizeMode = Resize::scale;

    // ゲーム画面の背景
    // scaleの黒い帯には使わない
    Color backgroundColor = Color::black;

    bool bordered = true;
    FullscreenMode fullscreen = FullscreenMode::windowed;
    bool alwaysOnTop = false;
    CloseBehavior closeBehavior = CloseBehavior::quit;
  };

  // 開いている間はDrawTargetとして登録される
  struct WindowState final : DrawTarget
  {
    WindowState();

    void render(double alpha) override;
    void rememberValues() override;
    void onImageReleased(const ImageData* image) override;

    WindowSettings settings;
    SDL_Window* handle = nullptr;
    SDL_Renderer* renderer = nullptr;

    // このウインドウ用のGPU上の画像
    // 最初に描くときに作る
    std::unordered_map<const ImageData*, SDL_Texture*> textures;

    // setIcon()で読んだ画像
    // 開き直したときにも付けるため、Windowが消えるまで持つ
    SDL_Surface* icon = nullptr;

    // キーをInputへ渡すときの送り元
    // つないだ層を探すときにも使う
    const Window* owner = nullptr;

    // expandの間も値を保ち、scaleに戻したときに使う
    int gameWidth = 0;
    int gameHeight = 0;

    // 前の処理の周期の終わりの値で、開いた周期の間はない
    bool hasPrevious = false;
    int previousGameWidth = 0;
    int previousGameHeight = 0;
    Color previousBackgroundColor = Color::black;

    bool videoInitialized = false;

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

    // 0xRRGGBBの数値として変化させる
    Transition backgroundColorTransition;

    // 受け付けない値を渡されたセッターが返す、何も変えない変化
    Transition ignoredTransition;
  };

  // Windowの中身をライブラリの内部から読む
  struct WindowAccess
  {
    [[nodiscard]] static const WindowState& stateOf(const Window& window)
    {
      return *window.state_;
    }
  };

  // LoopCtrl::update()だけが呼ぶ
  void processEvents();

  // 文を折り返すときの、ゲーム画面の左端から右端までの幅
  // scaleでは、setScreenWidth()を.smooth()で変えている間も行き先の幅を返す
  // expandでは、ウインドウに今見えている範囲の幅を返す
  [[nodiscard]] int wrapScreenWidth(const Window& window);
}
