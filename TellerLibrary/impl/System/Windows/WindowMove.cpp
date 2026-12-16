#include <System/WindowMove.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dwmapi.h>

namespace Teller::Internal {
void waitForScreenRefresh() { DwmFlush(); }

bool moveWindow(SDL_Window *window, const SDL_Rect &area) {
  // SDL3による大きさの固定(WM_NCCALCSIZE)の対象
  const SDL_WindowFlags state = SDL_GetWindowFlags(window);
  if ((state & SDL_WINDOW_BORDERLESS) != 0 &&
      (state & SDL_WINDOW_RESIZABLE) == 0) {
    return SDL_SetWindowSize(window, area.w, area.h) &&
           SDL_SetWindowPosition(window, area.x, area.y);
  }

  const auto hwnd = static_cast<HWND>(
      SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                             SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
  RECT outer{}; // 枠を含む
  RECT client{};
  POINT origin{};
  if (!GetWindowRect(hwnd, &outer) || !GetClientRect(hwnd, &client) ||
      !ClientToScreen(hwnd, &origin)) {
    return SDL_SetError("GetWindowRect (%lu)", GetLastError());
  }

  const int frameWidth = (outer.right - outer.left) - client.right;
  const int frameHeight = (outer.bottom - outer.top) - client.bottom;

  // SWP_NOSENDCHANGINGは大きさの制限の回避用
  constexpr UINT flags = SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE |
                         SWP_NOCOPYBITS | SWP_NOSENDCHANGING;
  if (!SetWindowPos(hwnd, nullptr, area.x - (origin.x - outer.left),
                    area.y - (origin.y - outer.top), area.w + frameWidth,
                    area.h + frameHeight, flags)) {
    return SDL_SetError("SetWindowPos (%lu)", GetLastError());
  }
  return true;
}
} // namespace Teller::Internal
