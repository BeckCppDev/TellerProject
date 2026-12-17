#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// タグの解析
namespace Teller::Internal {
// オーバーフロー対策
constexpr int maxOutline = 1'000;
constexpr double maxFontSize = 1'000.0;

constexpr int maxAfterimageLayers = 64; // 残像の最大枚数

[[nodiscard]] double clampFontSize(double size); // NaNと0以下は0

struct TextColor {
  std::uint32_t rgb = 0xFFFFFF; // 0xRRGGBB
  bool rainbow = false;         // trueならrgbは無効

  [[nodiscard]] bool operator==(const TextColor &) const = default;
};

// 円周上の揺れ(本家の揺れの40〜43番)
struct TextCircle {
  double radius = 0.0;     // 0なら揺れなし
  double letterStep = 0.0; // 1文字ごとの角度(度)
  double turn = 0.0;       // 1周期ごとの角度(度)
};

// 1枚ごとに乱数でずらす残像
struct TextAfterimage {
  double spread = 0.0; // 最大のずれ(px)
  int layers = 0;      // 0なら残像なし
};

struct TextStyle {
  bool bold = false;
  bool italic = false;
  bool underline = false;
  bool strikethrough = false;

  int outline = 0; // 0なら縁取りなし

  TextColor color{0xFFFFFF};
  TextColor outlineColor{0x000000};
  double size = 16.0; // 1emのpx(0以下なら描画なし)
  double shake = 0.0; // 最大のずれ(px・0なら揺れなし)

  // 併用時はずれを加算
  TextCircle circle;
  TextCircle bubble;

  TextAfterimage afterimage;
};

// 文字の間隔
enum class TextPace {
  none,   // 1文字目と改行
  font,   // フォントの速さ(毎回取得)
  tagged, // [speed]タグの速さ
};

// [wait]の合計と文字の間隔
struct TextDelay {
  std::int64_t waitNanoseconds = 0; // [wait=1_sec]など
  std::int64_t waitFrames = 0;      // [wait=10_frames]など
  TextPace pace = TextPace::none;
  double lettersPerSecond = 0.0; // tagged用(0なら間隔なし)
  bool inSpeedTag = false;       // 1文字目でも有効
};

// タグを除いた文(delaysとstylesはlettersと同じ順)
struct TextScript {
  std::u32string letters; // 維持: \n / 除去: \r
  std::vector<TextDelay> delays;
  std::vector<TextStyle> styles;
  TextDelay end;                     // 末尾の[wait]
  std::vector<std::string> defaults; // {}の初期値
};

// valuesは{}の値(不足分は初期値)
// タグの外の値はタグとして無効
[[nodiscard]] TextScript
parseTextMarkup(std::string_view text, const TextStyle &baseStyle,
                std::span<const std::string> values = {});

// 戻り値は周期の数(小数あり)
// fontSpeedは1秒あたりの文字数(0なら間隔なし)
[[nodiscard]] double delayFrames(const TextDelay &delay, double fontSpeed,
                                 int fps);
} // namespace Teller::Internal
