#pragma once

#include <Teller/Input/ButtonState.hpp>
#include <Teller/Input/Input.hpp>

#include <vector>

namespace Teller
{
  class Window;
}

// 入力は2段階で扱う
// 1. OSからの通知とセッターの呼び出しを、ButtonRecordに書き留める
// 2. LoopCtrl::update()の中のcommit()で、書き留めた分からButtonStateを作る
namespace Teller::Internal
{
  // 前のcommit()から後の入力
  struct ButtonRecord
  {
    // どちらか一方でも押していれば押されているとする
    bool heldByDevice = false;
    bool heldByProgram = false;

    // heldByDeviceがLogから渡されたものか
    // heldByDeviceがtrueの間だけ意味を持つ
    bool forwarded = false;

    // Signal::normalで呼ばれたか
    // falseのままcommit()を迎えると、heldByProgramをfalseにする
    bool calledByProgram = false;

    bool clicked = false;
    bool released = false;

    // clickの回数が奇数ならtrue
    bool toggleFlipped = false;

    // Signal::click、press、releaseで渡された値
    bool clickSignaled = false;
    bool pressSignaled = false;
    bool releaseSignaled = false;

    [[nodiscard]] bool isHeld() const
    {
      return heldByDevice || heldByProgram;
    }
  };

  struct InputState
  {
    // windowの参照を保存するだけで、windowのメンバ関数は呼ばない
    InputState(const Window& window, int buttonCount);
    ~InputState();

    InputState(const InputState&) = delete;
    InputState& operator=(const InputState&) = delete;

    void pressByDevice(int button, bool fromLog = false);
    void releaseByDevice(int button);
    // セッターで押しているボタンは押したまま
    void releaseAllByDevice();

    void signalByProgram(int button, Signal signal);

    void commit();

    // 書き留めた分の入れ替わりは消さず、次のcommit()で反映する
    void resetToggle();

    [[nodiscard]] ButtonState read(int button) const;

    // つないだWindowが破棄されるとnullptrになる
    const Window* window;

    // ボタンの番号で引く
    std::vector<ButtonRecord> records;
    std::vector<ButtonState> states;

    // Logから渡されたボタンを、前のcommit()から後に離したか
    bool forwardedReleased = false;

    // commit()で確定した値
    bool forwarded = false;
  };
}
