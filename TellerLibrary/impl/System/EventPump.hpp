#pragma once

#include <SDL3/SDL.h>

// ウインドウを掴んでいる間: 移動・大きさの変更・メニュー・ボタンの押下中
namespace Teller::Internal {
// OSの通知の取り込み
void pumpEvents(bool runsWhileHeld);

// 掴んでいる間の待機(掴んでいなければ何もしない)
void pumpHeldUntil(Uint64 targetNs);

// 取り込み済みの通知の取り出し(1つずつ)
[[nodiscard]] bool takeEvent(SDL_Event &event);

// 掴まれているウインドウ(なければnullptr)
[[nodiscard]] SDL_Window *heldWindow();

// windowを掴んでいる場合のOSの処理の中断
// ウインドウの破棄と全画面の切り替えの前に限る
void cancelHold(SDL_Window *window);
} // namespace Teller::Internal
