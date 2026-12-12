// まだ作っていない

#include <Teller/System/System.hpp>

#include <SDL3/SDL.h>

namespace Teller::System
{
  Layout getKeyboardLayout()
  {
#ifndef NDEBUG
    static bool warned = false;
    if (!warned)
    {
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::System: getKeyboardLayout() is not implemented on Linux yet, so Layout::us is returned");
    }
#endif
    return Layout::us;
  }
}
