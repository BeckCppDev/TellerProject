#pragma once

#include <Teller/Text/Text.hpp>
#include <Teller/Units/Anchor.hpp>

#include <Graphics/DrawBus.hpp>
#include <Smooth/Transition.hpp>
#include <Text/FontState.hpp>
#include <Text/TextMarkup.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Teller::Internal {
struct LayerState;
struct TextState;

// 文全体の左上が原点(下が正)
struct LetterPlace {
  // 基準線の左端
  double x = 0.0;
  double y = 0.0;
  double size = 0.0; // 1emのpx(0なら描画なし)

  TextColor color;
  TextColor outlineColor;
};

struct PlacedGlyph {
  std::shared_ptr<ImageData> image;

  // 文字の原点からの左上の位置(下が正)
  double offsetX = 0.0;
  double offsetY = 0.0;

  std::size_t letter = 0; // 文字の番号
};

// 未表示の文字を含む
struct TextLayout {
  std::vector<LetterPlace> letters; // TextScript::lettersと同じ順
  std::vector<PlacedGlyph> rings;   // 縁取り(最背面)
  std::vector<PlacedGlyph> fills;   // 文字と線

  // 文全体の大きさ
  double width = 0.0;
  double height = 0.0;
};

// 同じ設定と値の文で共有
struct TextLayoutEntry {
  FontLook look;
  std::vector<std::string> values;
  TextScript script;

  // キーは折り返し幅(nulloptは折り返しなし)
  // 追加後も参照が有効なコンテナが必須
  std::map<std::optional<int>, TextLayout> layouts;
};

// 描画中の文1つ
struct DrawnTextState {
  DrawnTextState(const TextState &owner, std::uint64_t sequence);

  // アドレスの登録あり
  DrawnTextState(const DrawnTextState &) = delete;
  DrawnTextState &operator=(const DrawnTextState &) = delete;

  const TextState *owner; // Textの移動後も不変
  std::uint64_t sequence; // 全レイヤー共通の描画順

  // 基準点の座標(画面中央が原点 上が正)
  double x = 0.0;
  double y = 0.0;

  // 前の周期の値(draw()した周期は無効)
  bool hasPrevious = false;
  double previousX = 0.0;
  double previousY = 0.0;
  std::optional<int> previousWrapWidth; // nulloptは折り返しなし

  std::vector<std::string> values; // {}の値

  // 値の変更回数(補間の要否の判定用)
  std::uint64_t valueChanges = 0;
  std::uint64_t previousValueChanges = 0;

  std::size_t revealed = 0; // 表示済みの文字数
  double spentFrames = 0.0; // 次の文字の待ちの経過周期
  bool finished = false;    // 末尾の[wait]まで完了

  // 文字ごとの[shake]のずれ(x・yの順)
  std::vector<double> shakeOffsets;

  // 残像ごとのずれ(x・yの順 -1〜1)
  std::vector<double> afterimageOffsets;

  // 宣言順の変更禁止(上の値を参照)
  Transition xTransition;
  Transition yTransition;
};

struct TextState {
  TextState(Font &font, std::string markup);

  ~TextState(); // レイヤーからも削除

  TextState(const TextState &) = delete;
  TextState &operator=(const TextState &) = delete;

  // 初回のdraw()まで参照禁止(初期化順対策)
  Font *font;
  bool fontResolved = false;
  std::weak_ptr<FontState> fontState;

  std::weak_ptr<LayerState> layerState; // フォントの接続先

  std::string markup; // タグを含む

  // 初期値の解析は初回使用時
  bool defaultsResolved = false;
  std::vector<std::string> defaults;

  // 次回描画分の値(レイヤーには未登録)
  DrawnTextState base;

  std::map<int, std::unique_ptr<DrawnTextState>> drawn; // キーは番号
  int nextId = 0;

  // 次の補間用のみ保持
  // 追加後も参照が有効なコンテナが必須
  mutable std::vector<std::unique_ptr<TextLayoutEntry>> layouts;
};

struct TextAccess {
  [[nodiscard]] static const TextState &stateOf(const Text &text) {
    return *text.state_;
  }
};

const TextScript &scriptFor(const TextState &text, const FontLook &look,
                            const std::vector<std::string> &values);

// wrapWidthがnulloptなら折り返しなし
// フォントの読み込み前はnullptr
const TextLayout *layoutFor(const TextState &text, FontState &font,
                            const FontLook &look,
                            const std::vector<std::string> &values,
                            std::optional<int> wrapWidth);

// 座標はsetX()の目標値
// 折り返しなし: nullopt / 画面外: 0
std::optional<int> wrapWidthOf(const DrawnTextState &drawn,
                               const FontState &font);

// 補間後の値
struct TextLook {
  // 基準点の座標(画面中央が原点 上が正)
  double x = 0.0;
  double y = 0.0;

  // 文全体の大きさ
  double width = 0.0;
  double height = 0.0;

  Anchor anchor = Anchor::center;

  // 補間なしならpreviousはnullptr
  const TextLayout *now = nullptr;
  const TextLayout *previous = nullptr;
  const TextScript *script = nullptr;
  double alpha = 1.0; // 0なら前の周期(1なら現在)
};

// 描画不可ならnullopt
std::optional<TextLook> lookAt(const DrawnTextState &drawn, double alpha);

struct TextToRender {
  const DrawnTextState *drawn;
  TextLook look;
};

// 描画する画像1枚
struct GlyphQuad {
  const ImageData *image;

  // 画面の座標(整数)
  float left;
  float top;
  float width;
  float height;
  std::uint32_t rgb;  // 白の画像に乗算(0xRRGGBB)
  std::uint8_t alpha; // 255なら元の濃さ
};

// 奥から手前の順(centerXとcenterYは画面中央)
std::vector<GlyphQuad> glyphQuads(const TextToRender &text, double centerX,
                                  double centerY);

// 補間用の値の保存と未使用分の破棄
void rememberTextLooks();

// 1周期分の文字送りと演出の更新
void advanceTexts();
} // namespace Teller::Internal
