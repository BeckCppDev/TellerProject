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

  // 入力の機器の基底クラス
  // つないだWindowにフォーカスがある間だけ入力を受け取る
  class Input
  {
  public:
    virtual ~Input();

    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    // 全てのボタンのtoggleを、その場でfalseに戻す
    // その周期にセッターで押したボタンは、呼んだ順番によらず、次のLoopCtrl::update()でtoggleが入れ替わる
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
