#include <Teller/Undertale/Talk.hpp>

#include <SDL3/SDL.h>

#include <Undertale/ModState.hpp>
#include <Undertale/TalkState.hpp>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace Teller {
namespace {
void warnNoMod() {
#ifndef NDEBUG
  static bool warned = false;
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Talk: draw() needs a Mod");
#endif
}
} // namespace

Talk::Talk(std::initializer_list<Internal::TalkLine> lines)
    : state_(std::make_unique<Internal::TalkState>()) {
  std::vector<Internal::TalkScreen> round;
  const auto finishRound = [&] {
    if (!round.empty()) { // 空の回は除外
      state_->rounds.push_back(std::move(round));
    }
    round.clear();
  };

  for (const Internal::TalkLine &line : lines) {
    if (line.isNextTime) {
      finishRound();
    } else {
      round.push_back({line.speaker, line.text});
    }
  }
  finishRound();
}

Talk::~Talk() {
  Internal::ModState *mod = Internal::currentModState();
  if (mod != nullptr && mod->talkBox.isShownBy(this)) {
    mod->talkBox.close();
  }
}

void Talk::draw() {
  Internal::ModState *mod = Internal::currentModState();
  if (mod == nullptr) {
    warnNoMod();
    return;
  }

  Internal::TalkState &state = *state_;
  if (state.rounds.empty()) {
    return;
  }

  Internal::TalkBox &box = mod->talkBox;
  if (box.isShowing()) {
    if (box.isShownBy(this)) {
      state.lastDrawCycle = mod->cycle;
    }
    return;
  }

  // 毎周期の呼び出しによる再開始の防止
  const bool continued =
      state.lastDrawCycle.has_value() && mod->cycle - *state.lastDrawCycle <= 1;
  state.lastDrawCycle = mod->cycle;
  if (continued) {
    return;
  }

  const std::size_t round = std::min(state.talkCount, state.rounds.size() - 1);
  ++state.talkCount;
  box.begin(this, state.rounds[round]);
}
} // namespace Teller
