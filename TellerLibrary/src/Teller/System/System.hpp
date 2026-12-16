#pragma once

#include <Teller/Input/Keyboard.hpp>

// GNU拡張のlinuxマクロとの衝突回避
#if defined(linux)
#error "Teller::System needs -std=c++20, not -std=gnu++20"
#endif

// 実装はimpl/System/<OS名>/
namespace Teller::System {
enum class Platform {
  windows,
  linux,
};

[[nodiscard]] constexpr Platform getPlatform() {
#if defined(_WIN32)
  return Platform::windows;
#elif defined(__linux__)
  return Platform::linux;
#else
#error "Teller::System needs Windows or Linux"
#endif
}

// US配列とJIS配列以外はLayout::us
// 環境依存(TAS非対応)
[[nodiscard]] Layout getKeyboardLayout();
} // namespace Teller::System
