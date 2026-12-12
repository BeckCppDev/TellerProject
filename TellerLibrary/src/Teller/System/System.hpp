#pragma once

#include <Teller/Input/Keyboard.hpp>

// GNU拡張が定義するlinuxマクロがあるとPlatform::linuxが書けない
#if defined(linux)
#error "Teller::System::Platform::linux cannot be used while the linux macro is defined. Build with -std=c++20 instead of -std=gnu++20"
#endif

// OSに直接関わる関数
// 実装はimpl/System/<OS名>/にあり、CMakeLists.txtがビルドするOSの分だけを選ぶ
namespace Teller::System
{
  // ライブラリをビルドしたOS
  enum class Platform
  {
    windows,
    linux,
  };

  [[nodiscard]] constexpr Platform getPlatform()
  {
#if defined(_WIN32)
    return Platform::windows;
#elif defined(__linux__)
    return Platform::linux;
#else
#error "Teller::System supports only Windows and Linux"
#endif
  }

  // OSで選ばれている配列を返す
  // US配列とJIS配列のどちらでもないときは、警告を出してLayout::usを返す
  // 値はPCによって違うので、ゲームの処理をこの値で分けるとTASの再生結果がPCによって変わる
  [[nodiscard]] Layout getKeyboardLayout();
}
