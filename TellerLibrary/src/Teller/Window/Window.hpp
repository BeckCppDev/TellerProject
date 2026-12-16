#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Color.hpp>
#include <Teller/Units/NoLimit.hpp>
#include <Teller/Units/Pixels.hpp>

#include <concepts>
#include <memory>
#include <string>
#include <string_view>

namespace Teller {
// リサイズ時の描画
enum class Resize {
  scale,  // ゲーム画面ごと拡大(余白は黒帯)
  expand, // 表示範囲を拡張
};

namespace Internal {
struct WindowState;
struct WindowAccess;
} // namespace Internal

// open()前は.smooth()無効
class Window {
public:
  explicit Window();
  explicit Window(std::string_view title);

  // ゲーム画面とウインドウの大きさ
  explicit Window(std::string_view title, Pixels width, Pixels height);
  virtual ~Window();

  Window(const Window &) = delete;
  Window &operator=(const Window &) = delete;

  virtual void open();  // LoopCtrlが必要
  virtual void close(); // プログラムは継続
  [[nodiscard]] virtual bool isOpen() const;

  [[nodiscard]] virtual std::string getTitle() const;
  virtual void setTitle(std::string_view title);

  virtual void setIcon(AssetPath path); // PNGのみ

  // 枠を除いた大きさ
  [[nodiscard]] virtual int getWidth() const;
  [[nodiscard]] virtual int getHeight() const;

  // 中心位置とゲーム画面の大きさは維持
  // 縦横比の固定中は他方も連動
  virtual Change setWidth(Pixels width);
  virtual Change setHeight(Pixels height);

  // 制限なしなら0
  [[nodiscard]] virtual int getMinWidth() const;
  [[nodiscard]] virtual int getMinHeight() const;
  [[nodiscard]] virtual int getMaxWidth() const;
  [[nodiscard]] virtual int getMaxHeight() const;

  // 範囲外なら現在の大きさも補正
  virtual Change setMinWidth(Pixels width);
  virtual Change setMinHeight(Pixels height);
  virtual Change setMaxWidth(Pixels width);
  virtual Change setMaxHeight(Pixels height);
  virtual void setMinWidth(NoLimit);
  virtual void setMinHeight(NoLimit);
  virtual void setMaxWidth(NoLimit);
  virtual void setMaxHeight(NoLimit);

  // 幅÷高さ(固定なしなら0)
  [[nodiscard]] virtual double getAspectRatio() const;

  // 超過した辺を縮小(中心位置は維持)
  virtual Change setAspectRatio(int width, int height);
  virtual void setAspectRatio(NoLimit);

  // 黒帯の色は対象外
  [[nodiscard]] virtual Color getBackgroundColor() const;
  virtual Change setBackgroundColor(Color color);

  // expandではメインディスプレイの大きさ
  [[nodiscard]] virtual int getScreenWidth() const;
  [[nodiscard]] virtual int getScreenHeight() const;

  // expandでは無効
  virtual Change setScreenWidth(Pixels width);
  virtual Change setScreenHeight(Pixels height);

  // ウインドウ中心の座標(メインディスプレイ中央が原点 上が正)
  [[nodiscard]] virtual int getX() const;
  [[nodiscard]] virtual int getY() const;
  virtual Change setX(Pixels x);
  virtual Change setY(Pixels y);

  // 手動リサイズの可否
  [[nodiscard]] virtual bool isResizable() const;
  virtual void setResizable(bool resizable);
  // boolの誤渡し防止
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setResizable(T) = delete;

  [[nodiscard]] virtual Resize getResizeMode() const;
  virtual void setResizeMode(Resize mode);

  // タイトルバーと枠の有無
  [[nodiscard]] virtual bool isBordered() const;
  virtual void setBordered(bool bordered);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setBordered(T) = delete;

  // 全画面中の位置と大きさは復帰後の値
  // 解像度は維持
  [[nodiscard]] virtual bool isFullscreen() const;
  virtual void setFullscreen(bool fullscreen);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setFullscreen(T) = delete;

  [[nodiscard]] virtual bool isAlwaysOnTop() const;
  virtual void setAlwaysOnTop(bool alwaysOnTop);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setAlwaysOnTop(T) = delete;

  // 閉じるボタンによるプログラムの終了
  [[nodiscard]] virtual bool isQuitOnClose() const;
  virtual void setQuitOnClose(bool quit);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setQuitOnClose(T) = delete;

private:
  friend struct Internal::WindowAccess;

  std::unique_ptr<Internal::WindowState> state_;
};
} // namespace Teller
