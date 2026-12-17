#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Input/Keyboard.hpp>
#include <Teller/Loop/LoopCtrl.hpp>
#include <Teller/Units/FramesPerSecond.hpp>
#include <Teller/Units/Pixels.hpp>
#include <Teller/Window/Window.hpp>

#include <memory>
#include <string_view>

namespace Teller {
namespace Internal {
struct ModState;
struct ModAccess;
} // namespace Internal

// 初期値: 処理30fps / 描画60fps
class ModLoop : public LoopCtrl {
public:
  ~ModLoop() override;

  // 最初のupdate()の前のみ有効
  virtual void setCycle(FramesPerSecond logic);
  virtual void setCycle(FramesPerSecond logic, FramesPerSecond display);

  // 初回はウインドウも開く
  void update() override;

private:
  friend struct Internal::ModState;

  explicit ModLoop(Internal::ModState &mod);

  Internal::ModState &mod_;
};

// 1つのみ
class Mod {
  friend struct Internal::ModAccess;

  // 参照メンバより先に初期化
  std::unique_ptr<Internal::ModState> state_;

public:
  explicit Mod(std::string_view title);
  virtual ~Mod();

  Mod(const Mod &) = delete;
  Mod &operator=(const Mod &) = delete;
  Mod(Mod &&) = delete;
  Mod &operator=(Mod &&) = delete;

  ModLoop &loop;
  Window &window;
  Keyboard &keyboard; // 会話中のZとXは解放扱い

  // loop.update()とloop.isRunning()の一括呼び出し
  // 初回はウインドウを開くのみ
  // loop.update()との併用は禁止
  [[nodiscard]] virtual bool update();

  // 次に表示する文から反映
  virtual void setFont(AssetPath path, Pixels size = 28);
};
} // namespace Teller
