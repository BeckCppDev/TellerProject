#pragma once

#include <Teller/Units/FramesPerSecond.hpp>

#include <concepts>

namespace Teller {
namespace Internal {
struct LoopAccess;
}

// 数値としては処理の周期
struct LoopCycle {
  int logic = 0;
  int display = 0;

  constexpr operator int() const noexcept { return logic; }
};

// メインループの管理(1つのみ)
class LoopCtrl {
public:
  explicit LoopCtrl();                      // 30fps
  explicit LoopCtrl(FramesPerSecond logic); // 描画も同じ周期
  explicit LoopCtrl(FramesPerSecond logic, FramesPerSecond display);

  virtual ~LoopCtrl();

  LoopCtrl(const LoopCtrl &) = delete;
  LoopCtrl &operator=(const LoopCtrl &) = delete;

  // 終了要求後はfalse
  [[nodiscard]] virtual bool isRunning() const;

  virtual void quit(); // isRunning()をfalseに変更

  // ループの最後に呼び出し
  // 描画・音声・入力の更新と待機
  virtual void update();

  [[nodiscard]] virtual LoopCycle getCycle() const;

  // 起動からの経過(update()の回数基準)
  [[nodiscard]] virtual int getFrames() const;
  [[nodiscard]] virtual int getMs() const;
  [[nodiscard]] virtual double getSec() const;
  [[nodiscard]] virtual double getMin() const;

  // ウインドウを掴んでいる間の継続(falseなら音も停止)
  // 全てのウインドウが対象(Windowsのみ)
  [[nodiscard]] virtual bool isRunWhileHeld() const;
  virtual void setRunWhileHeld(bool run);
  // boolの誤渡し防止
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setRunWhileHeld(T) = delete;

private:
  friend struct Internal::LoopAccess;

  int logic_;
  int display_;
  bool runWhileHeld_ = true;
};
} // namespace Teller
