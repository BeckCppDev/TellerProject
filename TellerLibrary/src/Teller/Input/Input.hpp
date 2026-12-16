#pragma once

#include <Teller/Input/ButtonState.hpp>

#include <memory>

namespace Teller {
class Window;

namespace Internal {
struct InputState;
}

class Input {
public:
  virtual ~Input();

  Input(const Input &) = delete;
  Input &operator=(const Input &) = delete;

  // 即座にfalse
  virtual void resetToggle();

protected:
  explicit Input(const Window &window, int buttonCount);

  [[nodiscard]] Internal::InputState &inputState();
  [[nodiscard]] const Internal::InputState &inputState() const;

private:
  std::unique_ptr<Internal::InputState> state_;
};
} // namespace Teller
