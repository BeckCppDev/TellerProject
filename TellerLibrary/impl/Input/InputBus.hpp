#pragma once

#include <SDL3/SDL.h>

namespace Teller
{
  class Window;
}

// OSのキー入力は全てreceiveKey()とreleaseWindowKeys()を通す
// CapsLockのロックの状態はcommitLockKeys()だけがOSから読む
// TASではここで記録した入力に差し替える
// 入力はそのウインドウにつないだ全てのKeyboardに渡り、commitInputs()で確定する
namespace Teller::Internal
{
  // キーリピートは渡さない
  // forwardedは、Logのウインドウに入ったキーを渡すときだけtrueにする
  void receiveKey(const Window* window, SDL_Scancode scancode, bool down, bool forwarded = false);

  // フォーカスを失ったときと閉じたときに呼ぶ
  void releaseWindowKeys(const Window* window);

  // Windowが消える前に、つないだ全てのInputを切り離す
  void disconnectInputs(const Window* window);

  // LoopCtrl::update()だけが呼ぶ
  void commitInputs();

  // commitInputs()だけが呼ぶ
  void commitLockKeys();
}
