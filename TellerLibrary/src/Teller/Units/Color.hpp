#pragma once

#include <cstddef>
#include <cstdint>

namespace Teller {
namespace Internal {
struct ColorAccess;
}

// "#RRGGBB"か定数で指定
class Color {
public:
  template <std::size_t N>
  consteval Color(const char (&code)[N]) : rgb_(parseCode(code, N)) {}

  [[nodiscard]] constexpr std::uint8_t r() const noexcept {
    return static_cast<std::uint8_t>(rgb_ >> 16);
  }

  [[nodiscard]] constexpr std::uint8_t g() const noexcept {
    return static_cast<std::uint8_t>(rgb_ >> 8);
  }

  [[nodiscard]] constexpr std::uint8_t b() const noexcept {
    return static_cast<std::uint8_t>(rgb_);
  }

  [[nodiscard]] constexpr bool
  operator==(const Color &) const noexcept = default;

  static const Color black;
  static const Color white;
  static const Color red;
  static const Color green;
  static const Color blue;
  static const Color yellow;
  static const Color cyan;
  static const Color magenta;

private:
  // 内部用
  friend struct Internal::ColorAccess;
  struct RgbTag {};

  constexpr Color(RgbTag, std::uint32_t rgb) noexcept : rgb_(rgb) {}

  static consteval std::uint32_t hexDigit(char c) {
    if (c >= '0' && c <= '9') {
      return static_cast<std::uint32_t>(c - '0');
    }
    if (c >= 'A' && c <= 'F') {
      return static_cast<std::uint32_t>(c - 'A' + 10);
    }
    if (c >= 'a' && c <= 'f') {
      return static_cast<std::uint32_t>(c - 'a' + 10);
    }
    throw "Color needs #RRGGBB"; // コンパイルエラー用
  }

  static consteval std::uint32_t parseCode(const char *code,
                                           std::size_t length) {
    if (length != 8 || code[0] != '#') { // 終端のヌル文字を含む
      throw "Color needs #RRGGBB";
    }
    std::uint32_t rgb = 0;
    for (std::size_t i = 1; i < 7; ++i) {
      rgb = rgb * 16 + hexDigit(code[i]);
    }
    return rgb;
  }

  std::uint32_t rgb_;
};

inline constexpr Color Color::black{"#000000"};
inline constexpr Color Color::white{"#FFFFFF"};
inline constexpr Color Color::red{"#FF0000"};
inline constexpr Color Color::green{"#00FF00"};
inline constexpr Color Color::blue{"#0000FF"};
inline constexpr Color Color::yellow{"#FFFF00"};
inline constexpr Color Color::cyan{"#00FFFF"};
inline constexpr Color Color::magenta{"#FF00FF"};
} // namespace Teller
