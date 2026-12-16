#include <Teller/System/System.hpp>

#include <SDL3/SDL.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cwchar>

namespace Teller::System {
namespace {
// GetKeyboardType(0)の値
constexpr int enhancedKeyboard = 4; // USとドイツ語などで共通
constexpr int japaneseKeyboard = 7;

constexpr const wchar_t *usLayoutName = L"00000409";
constexpr const wchar_t *japaneseLayoutName = L"00000411";
} // namespace

Layout getKeyboardLayout() {
  const int type = GetKeyboardType(0);
  if (type == japaneseKeyboard) {
    return Layout::jp;
  }

  wchar_t name[KL_NAMELENGTH] = {};
  if (GetKeyboardLayoutNameW(name)) {
    if (std::wcscmp(name, usLayoutName) == 0) {
      return Layout::us;
    }
    // 日本語環境のUSキーボード
    if (std::wcscmp(name, japaneseLayoutName) == 0 &&
        type == enhancedKeyboard) {
      return Layout::us;
    }
  }

#ifndef NDEBUG
  static bool warned = false;
  if (!warned) {
    warned = true;
    // 配列名は16進数のみ
    char text[KL_NAMELENGTH] = {};
    for (int i = 0; i < KL_NAMELENGTH - 1 && name[i] != L'\0'; ++i) {
      text[i] = static_cast<char>(name[i]);
    }
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                "Teller::System: keyboard layout \"%s\" (type %d) is not "
                "supported",
                text, type);
  }
#endif
  return Layout::us;
}
} // namespace Teller::System
