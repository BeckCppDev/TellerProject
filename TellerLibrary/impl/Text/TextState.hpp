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

namespace Teller::Internal
{
  struct LayerState;
  struct TextState;

  // 文の中の1文字の置き場所
  // 位置は文全体を囲む箱の左上から見た値で、yは下向き
  struct LetterPlace
  {
    // 行のそろえ方を反映した、文字の原点(基準線の上の左端)
    double x = 0.0;
    double y = 0.0;

    // 1emのピクセル数で、0なら描かない
    double size = 0.0;

    TextColor color;
    TextColor outlineColor;
  };

  // 文字の絵1枚
  struct PlacedGlyph
  {
    std::shared_ptr<ImageData> image;

    // 文字の原点から見た絵の左上で、yは下向き
    // 大きさを補間するときは、この値も同じ割合で伸び縮みさせる
    double offsetX = 0.0;
    double offsetY = 0.0;

    // TextScript::lettersの何文字目か
    std::size_t letter = 0;
  };

  // 文の並べ方
  // まだ出していない文字も含めて並べるので、文字送りの途中で箱の大きさは変わらない
  struct TextLayout
  {
    // lettersと同じ並び
    std::vector<LetterPlace> letters;

    // 隣の文字の中身を隠さないよう、縁取りは全ての中身より奥に描く
    std::vector<PlacedGlyph> rings;

    // 文字の中身と線
    std::vector<PlacedGlyph> fills;

    // 文全体を囲む箱
    double width = 0.0;
    double height = 0.0;
  };

  // フォントの設定と{}の値の組1つ分の、読んだ文字列と並べ方
  // 同じ組になる出したものどうしで共有する
  struct TextLayoutEntry
  {
    FontLook look;
    std::vector<std::string> values;
    TextScript script;

    // 折り返す幅ごとの並べ方で、キーに値がないものは折り返さない並べ方
    // 同じ幅になる出したものどうしで共有する
    // 描く途中で足しても前の要素の場所が変わらないよう、std::mapで持つ
    // フォントを読み込むまでは作らない
    std::map<std::optional<int>, TextLayout> layouts;
  };

  // draw()で出した文1つ
  struct DrawnTextState
  {
    DrawnTextState(const TextState& owner, std::uint64_t sequence);

    // Transitionがアドレスを登録するので、コピーと移動を禁止する
    DrawnTextState(const DrawnTextState&) = delete;
    DrawnTextState& operator=(const DrawnTextState&) = delete;

    // Textを移動しても変わらない
    const TextState* owner;

    // 全ての層で通しの、draw()を呼んだ順
    std::uint64_t sequence;

    // 寄せ方の点の位置で、画面の中央が0、yは上が正
    double x = 0.0;
    double y = 0.0;

    // 前の処理の周期の終わりの位置で、draw()した周期の間はない
    bool hasPrevious = false;
    double previousX = 0.0;
    double previousY = 0.0;

    // 前の処理の周期の終わりの折り返す幅で、値がないのは折り返さないこと
    std::optional<int> previousWrapWidth;

    // {}の値で、{}が出てきた順に並べる
    std::vector<std::string> values;

    // 値を変えた回数
    // 前の処理の周期の終わりと比べ、値が変わったら文字を補間しない
    std::uint64_t valueChanges = 0;
    std::uint64_t previousValueChanges = 0;

    // 文字送り
    // 出した文字の数
    std::size_t revealed = 0;

    // 次の文字が出るまでの待ちのうち、もう過ぎた処理の周期の数
    double spentFrames = 0.0;

    // 最後の文字の後ろの[wait]まで待ち終えたらtrue
    bool finished = false;

    // 演出のでたらめなずれ
    // 処理の周期ごとに引き直し、震えと残像は途中の値に意味がないので補間しない
    // 文字ごとの[shake]のずれをx、yの順に並べる
    std::vector<double> shakeOffsets;

    // 残像の1枚ごとの-1から1のずれをx、yの順に並べる
    // 同じ1枚の中では全ての文字が同じだけずれる
    std::vector<double> afterimageOffsets;

    // 上の値を参照するので、値より後に並べる
    Transition xTransition;
    Transition yTransition;
  };

  struct TextState
  {
    TextState(Font& font, std::string markup);

    // 出しているものを層からも消す
    ~TextState();

    TextState(const TextState&) = delete;
    TextState& operator=(const TextState&) = delete;

    // 別のcppのグローバル変数のフォントはまだ作られていないことがあるので、中身は最初のdraw()まで読まない
    Font* font;
    bool fontResolved = false;
    std::weak_ptr<FontState> fontState;

    // 出したものを並べた層で、フォントがつないだ層
    std::weak_ptr<LayerState> layerState;

    // タグを含んだままの文字列
    std::string markup;

    // {}の初期値
    // 文字列を読むと警告が出ることがあるので、グローバル変数の初期化では読まず、最初に要るときに読む
    bool defaultsResolved = false;
    std::vector<std::string> defaults;

    // これから出すものの位置と{}の値で、層には並べない
    // valuesは初期値を読むまで空
    DrawnTextState base;

    // キーはdraw()が返した番号
    std::map<int, std::unique_ptr<DrawnTextState>> drawn;

    int nextId = 0;

    // フォントの設定と{}の値の組ごとの並べ方
    // 補間で前と今の2つを使うので、処理の周期の終わりに今の設定と出しているものの値の分だけ残す
    // 描く途中で足しても前の要素の場所が変わらないよう、unique_ptrで持つ
    // 描くときに作るので、constの文からも足せるようにする
    mutable std::vector<std::unique_ptr<TextLayoutEntry>> layouts;
  };

  // lookのフォントの設定とvaluesの{}の値で読んだ文字列を返す
  const TextScript& scriptFor(const TextState& text, const FontLook& look, const std::vector<std::string>& values);

  // lookのフォントの設定とvaluesの{}の値と折り返す幅での並べ方を返す
  // wrapWidthに値がなければ折り返さない
  // フォントを読み込んでいないときはnullptr
  const TextLayout* layoutFor(const TextState& text, FontState& font, const FontLook& look, const std::vector<std::string>& values, std::optional<int> wrapWidth);

  // 出したもの1つの今の折り返す幅
  // Font::setWrap(true)のときだけ値があり、setX()の行き先と寄せ方とゲーム画面の幅から求める
  // 位置が画面の外なら0になり、1行に1文字ずつ並ぶ
  std::optional<int> wrapWidthOf(const DrawnTextState& drawn, const FontState& font);

  // 描くときの、補間した値
  struct TextLook
  {
    // 寄せ方の点の位置で、画面の中央が0、yは上が正
    double x = 0.0;
    double y = 0.0;

    // 文全体を囲む箱の大きさ
    double width = 0.0;
    double height = 0.0;

    Anchor anchor = Anchor::center;

    // 今の並べ方と、補間するときの前の並べ方
    // 前の並べ方は、draw()した周期の間と、{}の値か文字の数が変わったときはnullptr
    const TextLayout* now = nullptr;
    const TextLayout* previous = nullptr;

    // 今の並べ方の元になった、文字ごとの見た目
    const TextScript* script = nullptr;

    // DrawTarget::render()と同じく、0で前の処理の周期の値、1で今の値
    double alpha = 1.0;
  };

  // フォントや層が消えて描けないときと、フォントを読み込んでいないときは値がない
  std::optional<TextLook> lookAt(const DrawnTextState& drawn, double alpha);

  // 描く文と補間した値
  struct TextToRender
  {
    const DrawnTextState* drawn;
    TextLook look;
  };

  // Windowが描く文字の絵1枚
  struct GlyphQuad
  {
    const ImageData* image;

    // 画面の座標で、整数のピクセルにそろえてある
    float left;
    float top;
    float width;
    float height;

    // 白い絵に掛ける0xRRGGBBの色
    std::uint32_t rgb;

    // 不透明度で、255なら元の濃さのまま
    std::uint8_t alpha;
  };

  // 奥から手前の順
  // centerXとcenterYは画面の中央の画面の座標
  std::vector<GlyphQuad> glyphQuads(const TextToRender& text, double centerX, double centerY);

  // LoopCtrl::update()が処理の周期の終わりに呼ぶ
  // 文の位置とフォントの設定を補間の前の値として覚え、使わなくなった並べ方と文字の絵を捨てる
  void rememberTextLooks();

  // LoopCtrl::update()が値を1周期分進めるときに呼ぶ
  // 文字送りを1周期分進め、演出のでたらめなずれを引き直す
  void advanceTexts();
}
