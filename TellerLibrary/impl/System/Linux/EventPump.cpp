#include <System/EventPump.hpp>

// 掴んでいる間も止まらない環境
namespace Teller::Internal {
void pumpEvents(bool) { SDL_PumpEvents(); }

void pumpHeldUntil(Uint64) {}

bool takeEvent(SDL_Event &event) {
  return SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST,
                        SDL_EVENT_LAST) > 0;
}

SDL_Window *heldWindow() { return nullptr; }

void cancelHold(SDL_Window *) {}
} // namespace Teller::Internal
