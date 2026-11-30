#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// 文字列の中の角括弧のタグを読み、どの文字をどれだけ待ってから出すかを決める
namespace Teller::Internal
{
  // {}に入れる値
  // 色はタグの中にだけ入れるので文字にしない
  struct TextValue
  {
    // isColorがtrueの間は使わない
    std::string text;

    bool isColor = false;

    // 0xRRGGBB
    std::uint32_t rgb = 0;

    [[nodiscard]] bool operator==(const TextValue&) const = default;
  };

  // 文字の絵の大きさが桁あふれしないよう縁の太さと文字の大きさを抑える
  constexpr int maxOutline = 1'000;
  constexpr double maxFontSize = 1'000.0;

  // 描く絵の数が膨れ上がらないよう残像の枚数を抑える
  constexpr int maxAfterimageLayers = 64;

  // 0以下とNaNは0、maxFontSizeより大きい値はmaxFontSizeにする
  [[nodiscard]] double clampFontSize(double size);

  // 文字や縁の色
  struct TextColor
  {
    // 0xRRGGBB
    std::uint32_t rgb = 0xFFFFFF;

    // trueなら時間とともに色が変わり、rgbは使わない
    bool rainbow = false;

    [[nodiscard]] bool operator==(const TextColor&) const = default;
  };

  // 本家の揺れの40から43番と同じく、円周上の点の分だけ文字をずらす
  struct TextCircle
  {
    // 0なら揺れない
    double radius = 0.0;

    // 度数で、1文字ごとの角度のずれ
    double letterStep = 0.0;

    // 度数で、処理の周期1回ごとに回る角度
    double turn = 0.0;
  };

  // 同じ文字を薄くしながら重ね、1枚ごとにでたらめにずらす
  struct TextAfterimage
  {
    // いちばん外側の1枚が片側にずれる最大のピクセル数
    double spread = 0.0;

    // 0なら残像なし
    int layers = 0;
  };

  // 1文字ごとの見た目
  struct TextStyle
  {
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;

    // 0なら縁取りなし
    int outline = 0;

    TextColor color{ 0xFFFFFF };
    TextColor outlineColor{ 0x000000 };

    // 1emのピクセル数で、0以下なら描かない
    double size = 16.0;

    // 片側に揺れる最大のピクセル数で、0なら揺れない
    double shake = 0.0;

    // [circle]と[bubble]は別々に持ち、両方あればずれを足し合わせる
    TextCircle circle;
    TextCircle bubble;

    TextAfterimage afterimage;
  };

  // 前の文字から空ける間隔を、どの速さで決めるか
  enum class TextPace
  {
    // 間隔を空けない(1文字目と改行)
    none,

    // フォントの文字送りの速さで決める
    // フォントの速さは文字を出すたびに読み直すので、途中で変えても反映される
    font,

    // [speed]のタグの速さで決める
    tagged,
  };

  // 1文字が出るまでの待ち
  // 待ちは「直前の[wait]の合計」と「前の文字からの間隔」を足したもの
  struct TextDelay
  {
    // [wait=1_sec]や[wait=500_ms]の合計
    std::int64_t waitNanoseconds = 0;

    // [wait=10_frames]の合計で、処理の周期で数える
    std::int64_t waitFrames = 0;

    TextPace pace = TextPace::none;

    // paceがtaggedのときの1秒あたりの文字数で、0なら間隔を空けない
    double lettersPerSecond = 0.0;
  };

  // タグを取り除いた文と、各文字が出るまでの待ち
  struct TextScript
  {
    // 改行は\nのまま入り、\rは取り除く
    std::u32string letters;

    // lettersと同じ並び
    std::vector<TextDelay> delays;

    // lettersと同じ並び
    std::vector<TextStyle> styles;

    // 最後の文字の後ろにある[wait]
    // これを待ち終えると文字送りが終わったことになる
    TextDelay end;
  };

  // baseStyleはタグのない部分の見た目
  // valuesは{}に出てきた順に入れる
  // checkValueCountがtrueなら{}と値の数の食い違いを警告する
  [[nodiscard]] TextScript parseTextMarkup(std::string_view text, const TextStyle& baseStyle, std::span<const TextValue> values = {}, bool checkValueCount = false);

  // delayを待ち終えるのに要る処理の周期の数で、小数になることがある
  // fontSpeedはフォントの文字送りの速さ(1秒あたりの文字数)で、0なら間隔を空けない
  // fpsは処理の周期
  [[nodiscard]] double delayFrames(const TextDelay& delay, double fontSpeed, int fps);
}
