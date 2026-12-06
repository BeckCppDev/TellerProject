#include <Teller/Loop/LoopCtrl.hpp>

#include <Audio/AudioBus.hpp>
#include <Graphics/DrawBus.hpp>
#include <Input/InputBus.hpp>
#include <Log/LogBus.hpp>
#include <Loop/ClockInternal.hpp>
#include <Smooth/Transition.hpp>
#include <Text/TextState.hpp>
#include <Window/WindowInternal.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <string>

namespace Teller::Internal
{
  namespace
  {
    // LoopCtrlを作る前に部品が使う周期と、引数なしで作ったLoopCtrlの周期
    constexpr int defaultFps = 30;

    // 別のcppのグローバル変数の初期化から使われるので、定数だけで初期化する
    struct ClockState
    {
      // 一度でも作ったらtrueのまま戻さない
      bool created = false;

      bool active = false;

      // Windowのバツからも終了を予約するので、LoopCtrlの外に置く
      bool running = true;

      int logicFps = defaultFps;
      std::uint64_t frames = 0;
    };
    ClockState clockState;

    // 待ち時間の調整にだけ使う
    // ゲームの計算に使うとTASの再現性が崩れる
    struct PacingState
    {
      bool started = false;
      Uint64 baseNs = 0;
      std::uint64_t ticksSinceBase = 0;
    };
    PacingState pacing;

    // デバッグビルドとリリースビルドの両方で止める
    [[noreturn]] void stopWithError(const std::string& message)
    {
      SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", message.c_str());
      // SDL_Init()の前でも呼べる
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Teller", message.c_str(), nullptr);
      std::exit(EXIT_FAILURE);
    }

    void requirePositive(int fps, const char* name)
    {
      if (fps > 0)
      {
        return;
      }
      stopWithError(std::string("Teller::LoopCtrl: ") + name + " must be greater than 0, but " + std::to_string(fps) + " was given, so the program stops");
    }

    int saturatedInt(std::uint64_t value)
    {
      constexpr auto maxInt = static_cast<std::uint64_t>((std::numeric_limits<int>::max)());
      return static_cast<int>(value < maxInt ? value : maxInt);
    }

    void waitUntil(Uint64 targetNs)
    {
      const Uint64 now = SDL_GetTicksNS();
      if (now < targetNs)
      {
        SDL_DelayPrecise(targetNs - now);
      }
    }

    // 描画の周期のframe回目を描く時刻
    Uint64 displayTimeNs(int displayFps, std::uint64_t frame)
    {
      return pacing.baseNs + frame * SDL_NS_PER_SECOND / static_cast<Uint64>(displayFps);
    }

    // 処理の周期のtick回目の間に入る描画の周期ごとに描く
    // 描画の周期の方が遅いと1回も描かないことがある
    void renderDisplayFrames(int logicFps, int displayFps, std::uint64_t tick)
    {
      const std::uint64_t first = firstDisplayFrame(logicFps, displayFps, tick);
      const std::uint64_t end = firstDisplayFrame(logicFps, displayFps, tick + 1);
      for (std::uint64_t frame = first; frame < end; ++frame)
      {
        // 次に描く時刻も過ぎていれば飛ばす
        if (frame + 1 < end && displayTimeNs(displayFps, frame + 1) <= SDL_GetTicksNS())
        {
          continue;
        }
        waitUntil(displayTimeNs(displayFps, frame));
        deliverDraw(displayAlpha(logicFps, displayFps, tick, frame));
      }
    }
  }

  int clockFps()
  {
    return clockState.logicFps;
  }

  bool isClockActive()
  {
    return clockState.active;
  }

  std::uint64_t clockFrames()
  {
    return clockState.frames;
  }

  void requireLoopCtrl(const char* caller)
  {
    if (clockState.active)
    {
      return;
    }
    stopWithError(std::string(caller) + " needs a LoopCtrl, but there is none, so the program stops");
  }

  void requestQuit()
  {
    clockState.running = false;
  }

  // frame / displayFps >= logicTick / logicFpsとなる最小のframe
  std::uint64_t firstDisplayFrame(int logicFps, int displayFps, std::uint64_t logicTick)
  {
    const auto logic = static_cast<std::uint64_t>(logicFps);
    const auto display = static_cast<std::uint64_t>(displayFps);
    return (logicTick * display + logic - 1) / logic;
  }

  double displayAlpha(int logicFps, int displayFps, std::uint64_t logicTick, std::uint64_t displayFrame)
  {
    // 1/lcm秒を1目盛りとすると、どちらの周期の始まりも整数になる
    const auto logic = static_cast<std::int64_t>(logicFps);
    const auto display = static_cast<std::int64_t>(displayFps);
    const std::int64_t lcm = std::lcm(logic, display);
    const std::int64_t ticksPerLogic = lcm / logic;
    const std::int64_t ticksPerDisplay = lcm / display;
    const std::int64_t sinceLogicStart = static_cast<std::int64_t>(displayFrame) * ticksPerDisplay - static_cast<std::int64_t>(logicTick) * ticksPerLogic;

    // 処理の周期の最後の目盛りで1になるよう1目盛り足す
    // 外挿はしないので1を超えない
    const double alpha = static_cast<double>(sinceLogicStart + 1) / static_cast<double>(ticksPerLogic);
    return std::clamp(alpha, 0.0, 1.0);
  }
}

namespace Teller
{
  LoopCtrl::LoopCtrl()
    : LoopCtrl(Internal::defaultFps)
  {
  }

  LoopCtrl::LoopCtrl(FramesPerSecond logic)
    : LoopCtrl(logic, logic)
  {
  }

  LoopCtrl::LoopCtrl(FramesPerSecond logic, FramesPerSecond display)
    : logic_(logic.value())
    , display_(display.value())
  {
    Internal::ClockState& clock = Internal::clockState;
    if (clock.created)
    {
      Internal::stopWithError("Teller::LoopCtrl: only one LoopCtrl can be made in a program, so the program stops");
    }

    Internal::requirePositive(logic_, "logic");
    Internal::requirePositive(display_, "display");

    clock.created = true;
    clock.active = true;
    clock.logicFps = logic_;
  }

  LoopCtrl::~LoopCtrl()
  {
    Internal::clockState.active = false;
    Internal::pacing = {};
  }

  bool LoopCtrl::isRunning() const
  {
    return Internal::clockState.running;
  }

  void LoopCtrl::quit()
  {
    Internal::requestQuit();
  }

  void LoopCtrl::update()
  {
    // 1周期分の音を作って出力機器へ送る
    // 長さは実時間ではなくlogicのfpsで決まるので、作る音は決定的になる
    Internal::deliverAudio();

    Internal::PacingState& pacing = Internal::pacing;
    const Uint64 now = SDL_GetTicksNS();

    if (!pacing.started)
    {
      pacing.started = true;
      pacing.baseNs = now;
      pacing.ticksSinceBase = 0;
    }

    // 周期の端数による誤差がたまらないよう、基準の時刻からn回目の時刻を求める
    const auto fps = static_cast<Uint64>(logic_);
    const Uint64 periodNs = SDL_NS_PER_SECOND / fps;
    // 基準の時刻から何回目の処理の周期か
    const std::uint64_t tick = pacing.ticksSinceBase;
    ++pacing.ticksSinceBase;
    Uint64 targetNs = pacing.baseNs + pacing.ticksSinceBase * SDL_NS_PER_SECOND / fps;

    if (now >= targetNs && now - targetNs >= periodNs)
    {
      // 更新が詰まるのを防ぐため、今を基準にし直す
      pacing.baseNs = now;
      pacing.ticksSinceBase = 0;
      targetNs = now;

      // 描く時刻も過ぎているので今の値で1回だけ描く
      Internal::deliverDraw(1.0);
    }
    else
    {
      Internal::renderDisplayFrames(logic_, display_, tick);
    }

    Internal::waitUntil(targetNs);

    // 値が次の周期に進む前に覚える
    Internal::rememberDrawn();

    Internal::advanceTransitions();

    // 文字送りも処理の周期ごとに1回分進める
    Internal::advanceTexts();
    ++Internal::clockState.frames;
    Internal::processEvents();
    Internal::commitInputs();

    // 通知を受け取った後に描く
    Internal::renderLogs();
  }

  LoopCycle LoopCtrl::getCycle() const
  {
    return LoopCycle{ .logic = logic_, .display = display_ };
  }

  int LoopCtrl::getFrames() const
  {
    return Internal::saturatedInt(Internal::clockState.frames);
  }

  int LoopCtrl::getMs() const
  {
    return Internal::saturatedInt(Internal::clockState.frames * 1000 / static_cast<std::uint64_t>(logic_));
  }

  double LoopCtrl::getSec() const
  {
    return static_cast<double>(Internal::clockState.frames) / static_cast<double>(logic_);
  }

  double LoopCtrl::getMin() const
  {
    return getSec() / 60.0;
  }
}
