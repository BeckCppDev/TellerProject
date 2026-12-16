#include <Teller/System/System.hpp>

#include <SDL3/SDL.h>

namespace Teller::System {
Layout getKeyboardLayout() {
#ifndef NDEBUG
  static bool warned = false;
  if (!warned) {
    warned = true;
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                "Teller::System: getKeyboardLayout() is not supported on "
                "Linux");
  }
#endif
  return Layout::us;
}
} // namespace Teller::System
