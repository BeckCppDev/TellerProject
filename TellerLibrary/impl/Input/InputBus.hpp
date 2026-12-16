#pragma once

#include <SDL3/SDL.h>

namespace Teller {
class Window;
}

// キー入力の入口(commitInputs()で確定)
// TASの差し替え箇所
namespace Teller::Internal {
// キーリピートは対象外
// forwardedはLogからの転送
void receiveKey(const Window *window, SDL_Scancode scancode, bool down,
                bool forwarded = false);

// フォーカス喪失時とclose()用
void releaseWindowKeys(const Window *window);
void disconnectInputs(const Window *window); // Windowのデストラクタ用

void commitInputs();   // LoopCtrl::update()専用
void commitLockKeys(); // commitInputs()専用
} // namespace Teller::Internal
