#pragma once

#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Number.hpp>
#include <Teller/Units/Pixels.hpp>

#include <array>
#include <concepts>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Teller {
class Font;
class Text;

namespace Internal {
struct TextState;
struct TextAccess;

// {}に渡せる型
template <class T>
concept TextValue =
    Number<T> || std::convertible_to<const T &, std::string_view>;

// 最短の桁数(NaNと無限大はnullopt)
[[nodiscard]] std::optional<std::string> numberText(long long value);
[[nodiscard]] std::optional<std::string> numberText(unsigned long long value);
[[nodiscard]] std::optional<std::string> numberText(float value);
[[nodiscard]] std::optional<std::string> numberText(double value);

// digitsは小数点以下の桁数
[[nodiscard]] std::optional<std::string> numberText(double value, int digits);

template <TextValue T>
[[nodiscard]] std::optional<std::string> valueText(const T &value) {
  if constexpr (std::same_as<T, char>) { // 文字として表示
    return std::string(1, value);
  } else if constexpr (std::same_as<T, float>) { // floatの桁数の維持
    return numberText(value);
  } else if constexpr (std::floating_point<T>) {
    return numberText(static_cast<double>(value));
  } else if constexpr (std::signed_integral<T>) {
    return numberText(static_cast<long long>(value));
  } else if constexpr (std::unsigned_integral<T>) {
    return numberText(static_cast<unsigned long long>(value));
  } else {
    return std::string(std::string_view(value));
  }
}
} // namespace Internal

// 描画中の文1つ
class DrawnText {
public:
  void erase();

  [[nodiscard]] bool isDrawn() const; // 無効な番号でも警告なし

  // 基準点の座標(画面中央が原点 上が正)
  [[nodiscard]] double getX() const;
  [[nodiscard]] double getY() const;
  Change setX(Pixels x);
  Change setY(Pixels y);

  [[nodiscard]] bool isFinished() const; // 末尾の[wait]の完了後にtrue

  void skip();    // 残りを一括表示
  void restart(); // 最初から表示

  // {}を順に置換(同じ個数が必須)
  template <Internal::TextValue... Values>
  void setValues(const Values &...values) {
    const std::array<std::optional<std::string>, sizeof...(Values)> texts{
        Internal::valueText(values)...};
    setValueList(texts);
  }

  // index番目の{}のみ置換(0から)
  template <Internal::TextValue T> void setValueAt(int index, const T &value) {
    setValueItem(index, Internal::valueText(value));
  }

  // digitsは小数点以下の桁数(0〜20)
  template <Number T>
    requires(!std::same_as<T, char>)
  void setValueAt(int index, T value, int digits) {
    setValueItem(index,
                 Internal::numberText(static_cast<double>(value), digits));
  }

private:
  friend class Text;

  DrawnText(Internal::TextState *state, int id) noexcept;

  // nulloptはNaNか無限大
  void setValueList(std::span<const std::optional<std::string>> values);
  void setValueItem(int index, const std::optional<std::string> &value);

  Internal::TextState *state_;
  int id_;
};

// 文1つ(複数描画可)
// フォントの設定よりタグを優先
class Text {
public:
  // UTF-8({と}の間は初期値)
  Text(Font &font, std::string_view text);

  virtual ~Text();

  // 描画中の文はコピー対象外
  Text(const Text &other);
  Text &operator=(const Text &other);

  // 描画中の文も移動
  Text(Text &&other) noexcept;
  Text &operator=(Text &&other) noexcept;

  // 戻り値は番号(失敗時は-1)
  virtual int draw();

  virtual void erase(); // 全て消去

  [[nodiscard]] virtual bool isDrawn() const; // 1つでも描画中ならtrue

  [[nodiscard]] virtual int getNextId() const; // 次のdraw()の戻り値

  // ゲッターは次回描画分の値
  [[nodiscard]] virtual double getX() const;
  [[nodiscard]] virtual double getY() const;

  // セッターは描画中の文にも適用
  virtual Change setX(Pixels x);
  virtual Change setY(Pixels y);

  [[nodiscard]] virtual bool isFinished() const; // 全て完了後にtrue

  virtual void skip();
  virtual void restart();

  // {}を順に置換(同じ個数が必須)
  template <Internal::TextValue... Values>
  void setValues(const Values &...values) {
    const std::array<std::optional<std::string>, sizeof...(Values)> texts{
        Internal::valueText(values)...};
    setValueList(texts);
  }

  // index番目の{}のみ置換(0から)
  template <Internal::TextValue T> void setValueAt(int index, const T &value) {
    setValueItem(index, Internal::valueText(value));
  }

  // digitsは小数点以下の桁数(0〜20)
  template <Number T>
    requires(!std::same_as<T, char>)
  void setValueAt(int index, T value, int digits) {
    setValueItem(index,
                 Internal::numberText(static_cast<double>(value), digits));
  }

  [[nodiscard]] virtual DrawnText operator[](int id);

protected:
  // nulloptはNaNか無限大
  virtual void setValueList(std::span<const std::optional<std::string>> values);
  virtual void setValueItem(int index, const std::optional<std::string> &value);

private:
  friend struct Internal::TextAccess;

  std::unique_ptr<Internal::TextState> state_;
};
} // namespace Teller
