#include <System/WindowMove.hpp>

namespace Teller::Internal {
// 共通の待機手段なし
void waitForScreenRefresh() {}

bool moveWindow(SDL_Window *window, const SDL_Rect &area) {
  return SDL_SetWindowSize(window, area.w, area.h) &&
         SDL_SetWindowPosition(window, area.x, area.y);
}
} // namespace Teller::Internal
