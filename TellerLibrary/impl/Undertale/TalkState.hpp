#pragma once

#include <Teller/Undertale/Talk.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Teller::Internal {
// 会話の1画面分
struct TalkScreen {
  const Speaker *speaker = nullptr;
  std::string text;
};

struct TalkState {
  // 回ごとの画面(空の回は除外)
  std::vector<std::vector<TalkScreen>> rounds;

  std::size_t talkCount = 0; // 開始した回数
  std::optional<int> lastDrawCycle;
};
} // namespace Teller::Internal
