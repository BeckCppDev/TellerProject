#pragma once

#include <SDL3/SDL.h>

namespace Teller::Internal {
// 移動と描画を同じコマに揃えるための待機
void waitForScreenRefresh();

// 位置と大きさの同時変更
// areaは枠を除いた範囲(SDL3の座標)
[[nodiscard]] bool moveWindow(SDL_Window *window, const SDL_Rect &area);
} // namespace Teller::Internal
