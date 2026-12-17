#include <Teller/Loop/LoopCtrl.hpp>

#include <Audio/AudioBus.hpp>
#include <Graphics/DrawBus.hpp>
#include <Input/InputBus.hpp>
#include <Log/LogBus.hpp>
#include <Loop/ClockInternal.hpp>
#include <Smooth/Transition.hpp>
#include <System/EventPump.hpp>
#include <Text/TextState.hpp>
#include <Window/WindowInternal.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <string>

namespace Teller::Internal {
namespace {
constexpr int defaultFps = 30; // LoopCtrlの作成前も使用

// 定数初期化のみ(初期化順対策)
struct ClockState {
  bool created = false; // 破棄後もtrue
  bool active = false;
  bool running = true;
  int logicFps = defaultFps;
  std::uint64_t frames = 0;
};
ClockState clockState;

// 待機専用(ゲームの計算に使用禁止)
struct PacingState {
  bool started = false;
  Uint64 baseNs = 0;
  std::uint64_t ticksSinceBase = 0;
};
PacingState pacing;

[[noreturn]] void stopWithError(const std::string &message) {
  SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", message.c_str());
  // SDL_Init()前でも可
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Teller", message.c_str(),
                           nullptr);
  std::exit(EXIT_FAILURE);
}

void requirePositive(int fps, const char *name) {
  if (fps > 0) {
    return;
  }
  stopWithError(std::string("Teller::LoopCtrl: ") + name + "(" +
                std::to_string(fps) + ") needs 1 or more");
}

int saturatedInt(std::uint64_t value) {
  constexpr auto maxInt =
      static_cast<std::uint64_t>((std::numeric_limits<int>::max)());
  return static_cast<int>(value < maxInt ? value : maxInt);
}

void waitUntil(Uint64 targetNs) {
  pumpHeldUntil(targetNs);
  const Uint64 now = SDL_GetTicksNS();
  if (now < targetNs) {
    SDL_DelayPrecise(targetNs - now);
  }
}

Uint64 displayTimeNs(int displayFps, std::uint64_t frame) {
  return pacing.baseNs +
         frame * SDL_NS_PER_SECOND / static_cast<Uint64>(displayFps);
}

// 0回の場合あり
void renderDisplayFrames(int logicFps, int displayFps, std::uint64_t tick) {
  const std::uint64_t first = firstDisplayFrame(logicFps, displayFps, tick);
  const std::uint64_t end = firstDisplayFrame(logicFps, displayFps, tick + 1);
  for (std::uint64_t frame = first; frame < end; ++frame) {
    // 遅延時は描画を省略
    if (frame + 1 < end &&
        displayTimeNs(displayFps, frame + 1) <= SDL_GetTicksNS()) {
      continue;
    }
    waitUntil(displayTimeNs(displayFps, frame));
    deliverDraw(displayAlpha(logicFps, displayFps, tick, frame));
  }
}
} // namespace

int clockFps() { return clockState.logicFps; }

bool isClockActive() { return clockState.active; }

std::uint64_t clockFrames() { return clockState.frames; }

void requireLoopCtrl(const char *caller) {
  if (clockState.active) {
    return;
  }
  stopWithError(std::string(caller) + " needs a LoopCtrl");
}

void requestQuit() { clockState.running = false; }

void LoopAccess::setCycle(LoopCtrl &loop, int logic, int display) {
  loop.logic_ = logic;
  loop.display_ = display;
  clockState.logicFps = logic;
}

// frame / displayFps >= logicTick / logicFpsの最小値
std::uint64_t firstDisplayFrame(int logicFps, int displayFps,
                                std::uint64_t logicTick) {
  const auto logic = static_cast<std::uint64_t>(logicFps);
  const auto display = static_cast<std::uint64_t>(displayFps);
  return (logicTick * display + logic - 1) / logic;
}

double displayAlpha(int logicFps, int displayFps, std::uint64_t logicTick,
                    std::uint64_t displayFrame) {
  // 1/lcm秒単位
  const auto logic = static_cast<std::int64_t>(logicFps);
  const auto display = static_cast<std::int64_t>(displayFps);
  const std::int64_t lcm = std::lcm(logic, display);
  const std::int64_t ticksPerLogic = lcm / logic;
  const std::int64_t ticksPerDisplay = lcm / display;
  const std::int64_t sinceLogicStart =
      static_cast<std::int64_t>(displayFrame) * ticksPerDisplay -
      static_cast<std::int64_t>(logicTick) * ticksPerLogic;

  // 周期の最後で1
  const double alpha = static_cast<double>(sinceLogicStart + 1) /
                       static_cast<double>(ticksPerLogic);
  return std::clamp(alpha, 0.0, 1.0);
}
} // namespace Teller::Internal

namespace Teller {
LoopCtrl::LoopCtrl() : LoopCtrl(Internal::defaultFps) {}

LoopCtrl::LoopCtrl(FramesPerSecond logic) : LoopCtrl(logic, logic) {}

LoopCtrl::LoopCtrl(FramesPerSecond logic, FramesPerSecond display)
    : logic_(logic.value()), display_(display.value()) {
  Internal::ClockState &clock = Internal::clockState;
  if (clock.created) {
    Internal::stopWithError("Teller::LoopCtrl: only one is allowed");
  }

  Internal::requirePositive(logic_, "logic");
  Internal::requirePositive(display_, "display");

  clock.created = true;
  clock.active = true;
  clock.logicFps = logic_;
}

LoopCtrl::~LoopCtrl() {
  Internal::clockState.active = false;
  Internal::pacing = {};
}

bool LoopCtrl::isRunning() const { return Internal::clockState.running; }

void LoopCtrl::quit() { Internal::requestQuit(); }

void LoopCtrl::update() {
  // 音の長さはlogicのfps基準
  Internal::deliverAudio();

  Internal::PacingState &pacing = Internal::pacing;
  const Uint64 now = SDL_GetTicksNS();

  if (!pacing.started) {
    pacing.started = true;
    pacing.baseNs = now;
    pacing.ticksSinceBase = 0;
  }

  // 誤差の蓄積防止
  const auto fps = static_cast<Uint64>(logic_);
  const Uint64 periodNs = SDL_NS_PER_SECOND / fps;
  const std::uint64_t tick = pacing.ticksSinceBase;
  ++pacing.ticksSinceBase;
  Uint64 targetNs =
      pacing.baseNs + pacing.ticksSinceBase * SDL_NS_PER_SECOND / fps;

  if (now >= targetNs && now - targetNs >= periodNs) {
    // 1周期以上の遅れは破棄
    pacing.baseNs = now;
    pacing.ticksSinceBase = 0;
    targetNs = now;
    Internal::deliverDraw(1.0); // 1回のみ描画
  } else {
    Internal::renderDisplayFrames(logic_, display_, tick);
  }

  Internal::waitUntil(targetNs);

  Internal::rememberDrawn(); // 値の更新前に限る
  Internal::updateHeldWindows();
  // ウインドウの移動は1周期に1回
  Internal::gatherWindowMoves();
  Internal::advanceTransitions();
  Internal::applyWindowMoves();
  Internal::advanceTexts();
  ++Internal::clockState.frames;
  Internal::processEvents(runWhileHeld_);
  Internal::commitInputs();
  Internal::renderLogs(); // 通知の受信後に限る
}

LoopCycle LoopCtrl::getCycle() const {
  return LoopCycle{.logic = logic_, .display = display_};
}

int LoopCtrl::getFrames() const {
  return Internal::saturatedInt(Internal::clockState.frames);
}

int LoopCtrl::getMs() const {
  return Internal::saturatedInt(Internal::clockState.frames * 1000 /
                                static_cast<std::uint64_t>(logic_));
}

double LoopCtrl::getSec() const {
  return static_cast<double>(Internal::clockState.frames) /
         static_cast<double>(logic_);
}

double LoopCtrl::getMin() const { return getSec() / 60.0; }

bool LoopCtrl::isRunWhileHeld() const { return runWhileHeld_; }

void LoopCtrl::setRunWhileHeld(bool run) { runWhileHeld_ = run; }
} // namespace Teller
