#pragma once

#include <Teller/Text/Font.hpp>

#include <Graphics/DrawBus.hpp>
#include <Smooth/Transition.hpp>
#include <Text/FontFile.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Teller::Internal
{
  struct LayerState;

  // 文字の絵の使い回しのキー
  // 色は描くときに掛けるのでキーに含めない
  struct GlyphKey
  {
    int glyph = 0;

    // 1emのピクセル数
    double size = 0.0;

    GlyphStyle style;

    [[nodiscard]] bool operator==(const GlyphKey&) const noexcept = default;
  };

  struct GlyphKeyHash
  {
    std::size_t operator()(const GlyphKey& key) const noexcept
    {
      std::size_t hash = std::hash<int>{}(key.glyph);
      const auto mix = [&hash](std::size_t value)
      {
        hash ^= value + 0x9E3779B97F4A7C15ull + (hash << 6) + (hash >> 2);
      };
      mix(std::hash<double>{}(key.size));
      mix(std::hash<int>{}(key.style.outline));
      mix((key.style.antialias ? 1u : 0u) | (key.style.bold ? 2u : 0u) | (key.style.italic ? 4u : 0u));
      return hash;
    }
  };

  // 下線と取り消し線の四角の使い回しのキー
  struct LineImageKey
  {
    int width = 0;
    int height = 0;

    [[nodiscard]] auto operator<=>(const LineImageKey&) const noexcept = default;
  };

  // 1文字分の絵と位置
  struct CachedGlyph
  {
    // 空白などの何も描かない文字はnullptr
    // 文の並べ方(TextLayout)も同じ絵を持つので、並べ方が残っている間は絵が消えない
    std::shared_ptr<ImageData> image;
    int left = 0;
    int top = 0;
    int advance = 0;
  };

  // 描き方を決めるフォントの設定
  // 文は、この値が変わったときだけ並べ直す
  struct FontLook
  {
    // 1emのピクセル数で、描ける範囲に収めてある
    double size = 16.0;

    // 0なら縁取りなし
    int outline = 0;

    // 0xRRGGBB
    std::uint32_t outlineColor = 0x000000;

    bool antialias = false;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;
    Anchor anchor = Anchor::center;

    [[nodiscard]] bool operator==(const FontLook&) const = default;
  };

  // Font1つの中身
  // Textは、Fontが消えたことを知れるようweak_ptrで持つ
  struct FontState
  {
    FontState(Layer& layer, std::filesystem::path writtenPath, std::filesystem::path sourceDirectory, double size);
    ~FontState();

    // Transitionがアドレスを登録するので、コピーと移動を禁止する
    FontState(const FontState&) = delete;
    FontState& operator=(const FontState&) = delete;

    // 別のcppのグローバル変数の層はまだ作られていないことがあるので、中身は最初のdraw()まで読まない
    Layer* layer;
    bool layerResolved = false;
    std::weak_ptr<LayerState> layerState;

    // 利用者が書いたパスと、そのパスを書いたcppのフォルダ
    std::filesystem::path writtenPath;
    std::filesystem::path sourceDirectory;

    // 読み込むまではnullptr
    std::unique_ptr<FontFile> file;

    // 読み込みを試すのは1回だけ
    bool loadAttempted = false;

    std::unordered_map<GlyphKey, CachedGlyph, GlyphKeyHash> glyphs;
    std::map<LineImageKey, std::shared_ptr<ImageData>> lineImages;

    // セッターで決めた値
    // .smooth()のEasing::outBackでは範囲の外に出ることがあり、描くときだけ範囲に収める
    double size;
    double outline = 0.0;

    // 1秒あたりの文字数で、0は一度に全部出すこと(Teller::instant)を表す
    double speed = 0.0;

    // 0xRRGGBBの数値として変化させる
    double outlineColor = 0.0;

    bool antialias = false;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;
    Anchor anchor = Anchor::center;

    // 折り返す幅は出した文ごとに位置で変わるので、FontLookに入れない
    bool wrap = false;

    // 前の処理の周期の終わりの値で、最初のloop.update()の前はない
    bool hasPrevious = false;
    FontLook previous{};

    // 上の値を参照するので、値より後に並べる
    Transition sizeTransition;
    Transition outlineTransition;
    Transition speedTransition;
    Transition outlineColorTransition;
  };

  // セッターで決めた値を、描ける範囲に収めて返す
  [[nodiscard]] FontLook currentLook(const FontState& font);

  // 読み込み済みならtrueを返す
  // 読み込みを試すのは1回だけで、失敗したときは警告を出してfalseを返す
  bool loadFontFile(FontState& font);

  // 文字の絵を探し、なければ作る
  // 戻り値の参照は、releaseUnusedGlyphs()を呼ぶまで使える
  const CachedGlyph& findGlyph(FontState& font, int glyph, double size, const GlyphStyle& style);

  // 下線と取り消し線の四角を探し、なければ作る
  std::shared_ptr<ImageData> findLineImage(FontState& font, int width, int height);

  // 処理の周期の終わりに呼ぶ
  // 全てのフォントの今の設定を、補間の前の値として覚える
  void rememberFontLooks();

  // 処理の周期の終わりに、文の並べ方を捨てた後で呼ぶ
  // 大きさを.smooth()で変えると大きさごとに絵が増え続けるので、どの文も使っていない絵を捨てる
  void releaseUnusedGlyphs();
}
