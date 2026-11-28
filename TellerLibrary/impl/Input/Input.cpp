#include <Teller/Input/Input.hpp>

#include <Input/InputBus.hpp>
#include <Input/InputState.hpp>

#include <cstddef>
#include <vector>

namespace Teller::Internal
{
  namespace
  {
    // グローバルのInputとWindowのデストラクタから呼ばれるので、破棄順に左右されないよう解放しない
    std::vector<InputState*>& inputs()
    {
      static auto* instance = new std::vector<InputState*>;
      return *instance;
    }

    // sourceはheldByDeviceかheldByProgramのどちらか
    // もう一方で既に押しているときは、押し直しとして数えない
    void hold(ButtonRecord& record, bool& source)
    {
      if (source)
      {
        return;
      }
      const bool wasHeld = record.isHeld();
      source = true;
      if (!wasHeld)
      {
        record.clicked = true;
        record.toggleFlipped = !record.toggleFlipped;
      }
    }

    // もう一方でまだ押しているときは、離したことにしない
    void unhold(ButtonRecord& record, bool& source)
    {
      if (!source)
      {
        return;
      }
      source = false;
      if (!record.isHeld())
      {
        record.released = true;
      }
    }
  }

  InputState::InputState(const Window& window, int buttonCount)
    : window(&window)
    , records(static_cast<std::size_t>(buttonCount))
    , states(static_cast<std::size_t>(buttonCount))
  {
    inputs().push_back(this);
  }

  InputState::~InputState()
  {
    std::erase(inputs(), this);
  }

  void InputState::pressByDevice(int button)
  {
    ButtonRecord& record = records[static_cast<std::size_t>(button)];
    hold(record, record.heldByDevice);
  }

  void InputState::releaseByDevice(int button)
  {
    ButtonRecord& record = records[static_cast<std::size_t>(button)];
    unhold(record, record.heldByDevice);
  }

  void InputState::releaseAllByDevice()
  {
    for (ButtonRecord& record : records)
    {
      unhold(record, record.heldByDevice);
    }
  }

  void InputState::setByProgram(int button, bool pressed)
  {
    ButtonRecord& record = records[static_cast<std::size_t>(button)];
    if (pressed)
    {
      hold(record, record.heldByProgram);
    }
    else
    {
      unhold(record, record.heldByProgram);
    }
  }

  void InputState::commit()
  {
    for (std::size_t index = 0; index < records.size(); ++index)
    {
      ButtonRecord& record = records[index];
      ButtonState& state = states[index];
      state.click = record.clicked;
      state.press = record.isHeld();
      state.release = record.released;
      if (record.toggleFlipped)
      {
        state.toggle = !state.toggle;
      }
      record.clicked = false;
      record.released = false;
      record.toggleFlipped = false;
    }
  }

  void InputState::resetToggle()
  {
    for (ButtonState& state : states)
    {
      state.toggle = false;
    }
  }

  ButtonState InputState::read(int button) const
  {
    return states[static_cast<std::size_t>(button)];
  }

  void releaseWindowKeys(const Window* window)
  {
    for (InputState* input : inputs())
    {
      if (input->window == window)
      {
        input->releaseAllByDevice();
      }
    }
  }

  void disconnectInputs(const Window* window)
  {
    for (InputState* input : inputs())
    {
      if (input->window == window)
      {
        input->releaseAllByDevice();
        input->window = nullptr;
      }
    }
  }

  void commitInputs()
  {
    for (InputState* input : inputs())
    {
      input->commit();
    }
  }
}

namespace Teller
{
  Input::Input(const Window& window, int buttonCount)
    : state_(std::make_unique<Internal::InputState>(window, buttonCount))
  {
  }

  Input::~Input() = default;

  void Input::resetToggle()
  {
    state_->resetToggle();
  }

  Internal::InputState& Input::inputState()
  {
    return *state_;
  }

  const Internal::InputState& Input::inputState() const
  {
    return *state_;
  }
}
