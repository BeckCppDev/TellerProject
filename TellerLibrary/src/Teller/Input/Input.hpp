#pragma once

#include <Teller/Input/ButtonState.hpp>

#include <memory>

namespace Teller
{
  class Window;

  namespace Internal
  {
    struct InputState;
  }

  // ボタンのセッターで作る判定
  enum class Signal
  {
    // 呼んだ周期の間だけ押していることにする
    // 呼び始めた周期の次のLoopCtrl::update()でclick、呼び続ける間press、呼ばなかった周期の次にreleaseになる
    normal,
    // click、press、releaseは、次のLoopCtrl::update()でその値だけを1回trueにし、toggleは変えない
    click,
    press,
    release,
  };

  // 入力の機器の基底クラス
  // つないだWindowにフォーカスがある間だけ入力を受け取る
  class Input
  {
  public:
    virtual ~Input();

    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    // 全てのボタンのtoggleを、その場でfalseに戻す
    // その周期にSignal::normalで押し始めたボタンは、呼んだ順番によらず、次のLoopCtrl::update()でtoggleが入れ替わる
    virtual void resetToggle();

  protected:
    // windowの参照を保存するだけなので、windowはopen()の前でもよい
    explicit Input(const Window& window, int buttonCount);

    [[nodiscard]] Internal::InputState& inputState();
    [[nodiscard]] const Internal::InputState& inputState() const;

  private:
    std::unique_ptr<Internal::InputState> state_;
  };
}
