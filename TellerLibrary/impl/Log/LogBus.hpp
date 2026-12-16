#pragma once

#include <SDL3/SDL.h>

namespace Teller {
class Window;
}

namespace Teller::Internal {
// Logのウインドウ宛てならtrue
[[nodiscard]] bool deliverLogEvent(const SDL_Event &event);

void renderLogs();

void disconnectLogs(const Window *window); // Windowのデストラクタ用
} // namespace Teller::Internal
