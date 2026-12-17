#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Anchor.hpp>
#include <Teller/Units/Degrees.hpp>
#include <Teller/Units/Pixels.hpp>

#include <concepts>
#include <memory>

namespace Teller {
class Layer;

namespace Internal {
struct ImageState;
struct ImageAccess;
} // namespace Internal

// 描画中の画像1つ
class DrawnImage {
public:
  void erase();
  [[nodiscard]] bool isDrawn() const; // 非表示中もtrue

  // 基準点の座標(画面中央が原点 上が正)
  [[nodiscard]] double getX() const;
  [[nodiscard]] double getY() const;
  Change setX(Pixels x);
  Change setY(Pixels y);

  // 拡大率(%)
  [[nodiscard]] double getScaleX() const;
  [[nodiscard]] double getScaleY() const;
  Change setScaleX(double percent); // 0以上
  Change setScaleY(double percent); // 0以上

  // boolの誤渡し防止
  template <std::same_as<bool> T> Change setScaleX(T) = delete;
  template <std::same_as<bool> T> Change setScaleY(T) = delete;

  // 度(時計回りが正)
  [[nodiscard]] double getRotation() const;
  Change setRotation(Degrees angle);

  [[nodiscard]] double getOpacity() const;
  Change setOpacity(double percent); // 0〜100
  template <std::same_as<bool> T> Change setOpacity(T) = delete;

  [[nodiscard]] bool isVisible() const;
  void setVisible(bool visible);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setVisible(T) = delete;

  [[nodiscard]] bool isFlipX() const;
  [[nodiscard]] bool isFlipY() const;
  void setFlipX(bool flip);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setFlipX(T) = delete;
  void setFlipY(bool flip);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setFlipY(T) = delete;

  // 座標・拡大・回転の基準点
  [[nodiscard]] Anchor getAnchor() const;
  void setAnchor(Anchor anchor);

  [[nodiscard]] int getFrame() const; // 0から
  void setFrame(int frame);
  [[nodiscard]] int getFrameCount() const;

  // 拡大前の大きさ
  [[nodiscard]] int getWidth() const;
  [[nodiscard]] int getHeight() const;

private:
  friend class Image;

  DrawnImage(Internal::ImageState *state, int id) noexcept;

  Internal::ImageState *state_;
  int id_;
};

// 画像1つ(複数描画可)
class Image {
public:
  // 読み込みは初回のdraw()
  Image(Layer &layer, AssetPath path);

  // 最大256コマ
  Image(Layer &layer, Internal::AssetPathList paths);

  virtual ~Image();

  // 描画中の画像はコピー対象外
  Image(const Image &other);
  Image &operator=(const Image &other);

  // 描画中の画像も移動
  Image(Image &&other) noexcept;
  Image &operator=(Image &&other) noexcept;

  // 戻り値は番号(失敗時は-1)
  virtual int draw();

  virtual void erase();                        // 全て消去
  [[nodiscard]] virtual bool isDrawn() const;  // 1つでも描画中ならtrue
  [[nodiscard]] virtual int getNextId() const; // 次のdraw()の戻り値

  // ゲッターは次回描画分の値
  [[nodiscard]] virtual double getX() const;
  [[nodiscard]] virtual double getY() const;
  [[nodiscard]] virtual double getScaleX() const;
  [[nodiscard]] virtual double getScaleY() const;
  [[nodiscard]] virtual double getRotation() const;
  [[nodiscard]] virtual double getOpacity() const;
  [[nodiscard]] virtual bool isVisible() const;
  [[nodiscard]] virtual bool isFlipX() const;
  [[nodiscard]] virtual bool isFlipY() const;
  [[nodiscard]] virtual Anchor getAnchor() const;
  [[nodiscard]] virtual int getFrame() const;

  // セッターは描画中の画像にも適用
  virtual Change setX(Pixels x);
  virtual Change setY(Pixels y);

  virtual Change setScaleX(double percent); // 0以上
  virtual Change setScaleY(double percent); // 0以上
  template <std::same_as<bool> T> Change setScaleX(T) = delete;
  template <std::same_as<bool> T> Change setScaleY(T) = delete;

  virtual Change setRotation(Degrees angle);

  virtual Change setOpacity(double percent); // 0〜100
  template <std::same_as<bool> T> Change setOpacity(T) = delete;

  virtual void setVisible(bool visible);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setVisible(T) = delete;
  virtual void setFlipX(bool flip);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setFlipX(T) = delete;
  virtual void setFlipY(bool flip);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setFlipY(T) = delete;
  virtual void setAnchor(Anchor anchor);
  virtual void setFrame(int frame);

  [[nodiscard]] virtual DrawnImage operator[](int id);

private:
  friend struct Internal::ImageAccess;

  // ImageAccess用
  explicit Image(std::unique_ptr<Internal::ImageState> state);

  std::unique_ptr<Internal::ImageState> state_;
};
} // namespace Teller
