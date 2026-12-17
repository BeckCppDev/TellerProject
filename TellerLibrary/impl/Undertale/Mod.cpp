#include <Teller/Undertale/Mod.hpp>

#include <Audio/AudioState.hpp>
#include <Loop/ClockInternal.hpp>
#include <Undertale/ModState.hpp>

#include <SDL3/SDL.h>

#include <string_view>

namespace Teller {
namespace {
// 定数初期化のみ(初期化順対策)
constinit Mod *currentMod = nullptr;

// toggleは維持
ButtonState hiddenIf(bool hides, const ButtonState &state) {
  if (!hides) {
    return state;
  }
  return {
      .click = false, .press = false, .release = false, .toggle = state.toggle};
}

void warnCycleNotPositive([[maybe_unused]] int logic,
                          [[maybe_unused]] int display) {
#ifndef NDEBUG
  static bool warned = false;
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::ModLoop: setCycle(%d, %d) needs 1 or more", logic,
              display);
#endif
}

void warnCycleTooLate() {
#ifndef NDEBUG
  static bool warned = false;
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::ModLoop: setCycle() is invalid after update()");
#endif
}

void warnUpdatedTwice() {
#ifndef NDEBUG
  static bool warned = false;
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::Mod: update() and loop.update() in the same loop");
#endif
}

// 会話中に押されたキーのみ(解放まで)
bool staysHidden(bool wasHidden, const ButtonState &state) {
  return wasHidden && !state.click && (state.press || state.release);
}
} // namespace

namespace Internal {
ModState::ModState(std::string_view title)
    : loop(*this), window(title, 640, 480), layer(window), channel(window),
      keyboard(window), talkBox(layer, channel) {}

void ModState::open() {
  if (opened) {
    return;
  }
  opened = true;
  window.open();
  openOutputDevice(); // 最初のplay()での停止の防止
}

ButtonState ModKeyboard::getZ() const { return hiddenIf(hidesZ_, rawZ()); }

ButtonState ModKeyboard::getX() const { return hiddenIf(hidesX_, rawX()); }

// 会話を閉じたキーによる再開始の防止
void ModKeyboard::updateHidden(bool wasTalking) {
  hidesZ_ = wasTalking || staysHidden(hidesZ_, rawZ());
  hidesX_ = wasTalking || staysHidden(hidesX_, rawX());
}

ModState *currentModState() {
  return currentMod == nullptr ? nullptr : &ModAccess::stateOf(*currentMod);
}
} // namespace Internal

ModLoop::ModLoop(Internal::ModState &mod)
    : LoopCtrl(FramesPerSecond(30), FramesPerSecond(60)), mod_(mod) {}

ModLoop::~ModLoop() = default;

void ModLoop::setCycle(FramesPerSecond logic) { setCycle(logic, logic); }

void ModLoop::setCycle(FramesPerSecond logic, FramesPerSecond display) {
  // 経過時間と.smooth()の速さの変化の防止
  if (mod_.opened) {
    warnCycleTooLate();
    return;
  }
  if (logic.value() <= 0 || display.value() <= 0) {
    warnCycleNotPositive(logic.value(), display.value());
    return;
  }
  Internal::LoopAccess::setCycle(*this, logic.value(), display.value());
}

void ModLoop::update() {
  mod_.open();
  ++mod_.directUpdates;

  const bool wasTalking = mod_.talkBox.isShowing();

  LoopCtrl::update();
  ++mod_.cycle;

  mod_.keyboard.updateHidden(wasTalking);
  mod_.talkBox.advance(mod_.keyboard.rawZ(), mod_.keyboard.rawX());
}

Mod::Mod(std::string_view title)
    : state_(std::make_unique<Internal::ModState>(title)), loop(state_->loop),
      window(state_->window), keyboard(state_->keyboard) {
  currentMod = this;
}

Mod::~Mod() { currentMod = nullptr; }

bool Mod::update() {
  Internal::ModState &state = *state_;

  // 1周期に2回進むループの検出
  if (state.usedModUpdate && state.directUpdates == 1) {
    warnUpdatedTwice();
  }
  state.usedModUpdate = true;

  if (state.opened) {
    state.loop.update();
  } else {
    state.open();
  }
  state.directUpdates = 0;
  return state.loop.isRunning();
}

void Mod::setFont(AssetPath path, Pixels size) {
  state_->talkBox.setFont(path, size);
}
} // namespace Teller
