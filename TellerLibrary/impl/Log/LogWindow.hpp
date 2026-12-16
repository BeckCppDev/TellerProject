#pragma once

// TELLER_LOG_ENABLEDがtrueの場合のみ

#include <Log/LogState.hpp>

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>

namespace Teller::Internal {
// 失敗時は解放済み
[[nodiscard]] bool openLogWindow(LogState &state);

void closeLogWindow(LogState &state); // linesは維持

// fontBytes・fontHeightRatio・textSizeの反映
void applyLogFont(LogState &state);

void releaseForwardedKeys(LogState &state);

void handleLogWindowEvent(LogState &state, const SDL_Event &event);

[[nodiscard]] std::uint64_t currentLogMs(); // LoopCtrl::getMs()と同じ
[[nodiscard]] std::string formatLogTime(std::uint64_t ms); // "01:02:03.456 -> "

void renderLogWindow(LogState &state); // logMutex()が必要
} // namespace Teller::Internal
