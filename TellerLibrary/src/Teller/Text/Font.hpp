#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Anchor.hpp>
#include <Teller/Units/Color.hpp>
#include <Teller/Units/Instant.hpp>
#include <Teller/Units/LettersPerSecond.hpp>
#include <Teller/Units/Pixels.hpp>

#include <concepts>
#include <memory>

namespace Teller {
class Layer;
class Text;

namespace Internal {
struct FontState;
struct FontAccess;
} // namespace Internal

// フォントと文字の設定
// 変更は使用中の文にも反映
class Font {
public:
  // 読み込みは初回のText::draw()
  Font(Layer &layer, AssetPath path, Pixels size = 16);
  virtual ~Font();

  Font(const Font &) = delete;
  Font &operator=(const Font &) = delete;

  [[nodiscard]] virtual double getSize() const; // 1emのpx
  virtual Change setSize(Pixels size);          // 0より大きく1000以下

  // 1秒あたりの文字数(0は一括表示)
  [[nodiscard]] virtual double getSpeed() const;

  // [speed]タグの範囲は対象外
  virtual Change setSpeed(LettersPerSecond speed);
  virtual void setSpeed(Instant); // 一括表示

  [[nodiscard]] virtual int getOutline() const; // 0なら縁取りなし
  virtual Change setOutline(Pixels thickness);  // 0〜1000(小数は切り捨て)

  [[nodiscard]] virtual Color getOutlineColor() const;
  virtual Change setOutlineColor(Color color);

  [[nodiscard]] virtual bool isAntialias() const; // falseなら2値描画
  virtual void setAntialias(bool antialias);
  // boolの誤渡し防止
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setAntialias(T) = delete;

  // タグでの解除不可
  [[nodiscard]] virtual bool isBold() const;
  virtual void setBold(bool bold);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setBold(T) = delete;
  [[nodiscard]] virtual bool isItalic() const;
  virtual void setItalic(bool italic);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setItalic(T) = delete;
  [[nodiscard]] virtual bool isUnderline() const;
  virtual void setUnderline(bool underline);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setUnderline(T) = delete;
  [[nodiscard]] virtual bool isStrikethrough() const;
  virtual void setStrikethrough(bool strikethrough);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setStrikethrough(T) = delete;

  // 座標と行揃えの基準点
  [[nodiscard]] virtual Anchor getAnchor() const;
  virtual void setAnchor(Anchor anchor);

  // 画面端での折り返し
  [[nodiscard]] virtual bool isWrap() const;
  virtual void setWrap(bool wrap);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setWrap(T) = delete;

private:
  friend class Text;
  friend struct Internal::FontAccess;

  std::shared_ptr<Internal::FontState> state_; // Textはweak_ptrで参照
};
} // namespace Teller
