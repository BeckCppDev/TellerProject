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

namespace Teller::System
{
  namespace
  {
    // GetKeyboardType(0)の値
    // 4はUSとドイツ語などで共通なので、配列の名前と合わせて見分ける
    constexpr int enhancedKeyboard = 4;
    constexpr int japaneseKeyboard = 7;

    constexpr const wchar_t* usLayoutName = L"00000409";
    constexpr const wchar_t* japaneseLayoutName = L"00000411";
  }

  Layout getKeyboardLayout()
  {
    const int type = GetKeyboardType(0);
    if (type == japaneseKeyboard)
    {
      return Layout::jp;
    }

    wchar_t name[KL_NAMELENGTH] = {};
    if (GetKeyboardLayoutNameW(name))
    {
      if (std::wcscmp(name, usLayoutName) == 0)
      {
        return Layout::us;
      }
      // 日本語の配列でUSキーボードを使っているとき
      if (std::wcscmp(name, japaneseLayoutName) == 0 && type == enhancedKeyboard)
      {
        return Layout::us;
      }
    }

#ifndef NDEBUG
    static bool warned = false;
    if (!warned)
    {
      warned = true;
      // 配列の名前は16進数の数字だけなので、そのままcharに移せる
      char text[KL_NAMELENGTH] = {};
      for (int i = 0; i < KL_NAMELENGTH - 1 && name[i] != L'\0'; ++i)
      {
        text[i] = static_cast<char>(name[i]);
      }
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::System: getKeyboardLayout() reads only US and JIS layouts, but the OS layout is \"%s\" (keyboard type %d), so Layout::us is returned", text, type);
    }
#endif
    return Layout::us;
  }
}
