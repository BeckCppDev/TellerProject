#pragma once

#include <Teller/Audio/Channel.hpp>
#include <Teller/Graphics/Layer.hpp>
#include <Teller/Input/Keyboard.hpp>
#include <Teller/Undertale/Mod.hpp>
#include <Teller/Window/Window.hpp>

#include <Undertale/TalkBox.hpp>

#include <string_view>

namespace Teller::Internal {
// 会話に使用したZとXを隠蔽
class ModKeyboard final : public Keyboard {
public:
  explicit ModKeyboard(const Window &window) : Keyboard(window) {}

  [[nodiscard]] ButtonState getZ() const override;
  [[nodiscard]] ButtonState getX() const override;

  // 隠蔽前の状態(会話用)
  [[nodiscard]] ButtonState rawZ() const { return Keyboard::getZ(); }
  [[nodiscard]] ButtonState rawX() const { return Keyboard::getX(); }

  // loop.update()の直後に呼び出し
  void updateHidden(bool wasTalking);

private:
  bool hidesZ_ = false;
  bool hidesX_ = false;
};

struct ModState {
  explicit ModState(std::string_view title);

  ModLoop loop; // 最初に宣言
  Window window;
  Layer layer;     // 会話用
  Channel channel; // 会話用
  ModKeyboard keyboard;
  TalkBox talkBox;

  // 2回目以降は無効
  void open();

  bool opened = false;
  int cycle = 0; // loop.update()の回数

  // Mod::update()とloop.update()の併用の検出用
  bool usedModUpdate = false;
  int directUpdates = 0; // 前回のMod::update()以降のloop.update()の回数
};

struct ModAccess {
  [[nodiscard]] static ModState &stateOf(const Mod &mod) { return *mod.state_; }
};

// Modがなければnullptr
[[nodiscard]] ModState *currentModState();
} // namespace Teller::Internal
