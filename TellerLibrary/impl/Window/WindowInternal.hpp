#pragma once

#include <Teller/Window/Window.hpp>
#include <Teller/Units/Color.hpp>

#include <Graphics/DrawBus.hpp>
#include <Smooth/Transition.hpp>

#include <SDL3/SDL.h>

#include <optional>
#include <string>

namespace Teller::Internal
{
  // セッターで決めた値
  // open()の前に決めた値は、open()でまとめてウインドウに反映する
  struct WindowSettings
  {
    std::string title;
    int width = 0;
    int height = 0;

    // 省略した軸は画面の中央に置く
    std::optional<int> x;
    std::optional<int> y;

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

  // 描く内容の通り道の受け取り手として、背景を塗って画面に出す
  // 通り道で届いた画像は描かない
  struct WindowState final : DrawListener
  {
    WindowState();

    void onFrame(std::span<const DrawMessage> messages) override;
    void onImageReleased(const ImageData* image) override;
    void onSourceReleased(const void* source) override;

    WindowSettings settings;
    SDL_Window* handle = nullptr;
    SDL_Renderer* renderer = nullptr;

    // キーをInputへ渡すときの送り元
    const Window* owner = nullptr;

    // コンストラクタで渡した大きさで固定する
    // setWidth()などはウインドウの大きさだけを変える
    int gameWidth = 0;
    int gameHeight = 0;

    bool videoInitialized = false;

    Transition widthTransition;
    Transition heightTransition;
    Transition xTransition;
    Transition yTransition;
  };

  // LoopCtrl::update()だけが呼ぶ
  void processEvents();
}
