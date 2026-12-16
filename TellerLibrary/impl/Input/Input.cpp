#include <Teller/Input/Input.hpp>

#include <Input/InputBus.hpp>
#include <Input/InputState.hpp>

#include <cstddef>
#include <vector>

namespace Teller::Internal {
namespace {
std::vector<InputState *> &inputs() {
  // 破棄順対策
  static auto *instance = new std::vector<InputState *>;
  return *instance;
}

// sourceはheldByDeviceかheldByProgram
void hold(ButtonRecord &record, bool &source) {
  if (source) {
    return;
  }
  const bool wasHeld = record.isHeld();
  source = true;
  if (!wasHeld) { // 二重の押下の除外
    record.clicked = true;
    record.toggleFlipped = !record.toggleFlipped;
  }
}

void unhold(ButtonRecord &record, bool &source) {
  if (!source) {
    return;
  }
  source = false;
  if (!record.isHeld()) {
    record.released = true;
  }
}
} // namespace

InputState::InputState(const Window &window, int buttonCount)
    : window(&window), records(static_cast<std::size_t>(buttonCount)),
      states(static_cast<std::size_t>(buttonCount)) {
  inputs().push_back(this);
}

InputState::~InputState() { std::erase(inputs(), this); }

void InputState::pressByDevice(int button, bool fromLog) {
  ButtonRecord &record = records[static_cast<std::size_t>(button)];
  if (!record.heldByDevice) {
    record.forwarded = fromLog;
  }
  hold(record, record.heldByDevice);
}

void InputState::releaseByDevice(int button) {
  ButtonRecord &record = records[static_cast<std::size_t>(button)];
  forwardedReleased =
      forwardedReleased || (record.heldByDevice && record.forwarded);
  unhold(record, record.heldByDevice);
}

void InputState::releaseAllByDevice() {
  for (ButtonRecord &record : records) {
    forwardedReleased =
        forwardedReleased || (record.heldByDevice && record.forwarded);
    unhold(record, record.heldByDevice);
  }
}

void InputState::pressByProgram(int button) {
  ButtonRecord &record = records[static_cast<std::size_t>(button)];
  record.calledByProgram = true;
  hold(record, record.heldByProgram);
}

void InputState::commit() {
  forwarded = forwardedReleased;
  forwardedReleased = false;
  for (std::size_t index = 0; index < records.size(); ++index) {
    ButtonRecord &record = records[index];
    ButtonState &state = states[index];
    forwarded = forwarded || (record.heldByDevice && record.forwarded);
    if (!record.calledByProgram) {
      unhold(record, record.heldByProgram);
    }
    state.click = record.clicked;
    state.press = record.isHeld();
    state.release = record.released;
    if (record.toggleFlipped) {
      state.toggle = !state.toggle;
    }
    record.calledByProgram = false;
    record.clicked = false;
    record.released = false;
    record.toggleFlipped = false;
  }
}

void InputState::resetToggle() {
  for (ButtonState &state : states) {
    state.toggle = false;
  }
}

ButtonState InputState::read(int button) const {
  return states[static_cast<std::size_t>(button)];
}

void releaseWindowKeys(const Window *window) {
  for (InputState *input : inputs()) {
    if (input->window == window) {
      input->releaseAllByDevice();
    }
  }
}

void disconnectInputs(const Window *window) {
  for (InputState *input : inputs()) {
    if (input->window == window) {
      input->releaseAllByDevice();
      input->window = nullptr;
    }
  }
}

void commitInputs() {
  commitLockKeys();
  for (InputState *input : inputs()) {
    input->commit();
  }
}
} // namespace Teller::Internal

namespace Teller {
Input::Input(const Window &window, int buttonCount)
    : state_(std::make_unique<Internal::InputState>(window, buttonCount)) {}

Input::~Input() = default;

void Input::resetToggle() { state_->resetToggle(); }

Internal::InputState &Input::inputState() { return *state_; }

const Internal::InputState &Input::inputState() const { return *state_; }
} // namespace Teller
