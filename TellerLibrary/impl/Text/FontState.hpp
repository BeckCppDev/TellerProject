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
#include <optional>
#include <unordered_map>
#include <vector>

namespace Teller::Internal {
struct LayerState;

// 文字の画像のキャッシュキー
struct GlyphKey {
  int glyph = 0;
  double size = 0.0; // 1emのpx
  GlyphStyle style;

  [[nodiscard]] bool operator==(const GlyphKey &) const noexcept = default;
};

struct GlyphKeyHash {
  std::size_t operator()(const GlyphKey &key) const noexcept {
    std::size_t hash = std::hash<int>{}(key.glyph);
    const auto mix = [&hash](std::size_t value) {
      hash ^= value + 0x9E3779B97F4A7C15ull + (hash << 6) + (hash >> 2);
    };
    mix(std::hash<double>{}(key.size));
    mix(std::hash<int>{}(key.style.outline));
    mix((key.style.antialias ? 1u : 0u) | (key.style.bold ? 2u : 0u) |
        (key.style.italic ? 4u : 0u));
    return hash;
  }
};

// 下線と取り消し線のキャッシュキー
struct LineImageKey {
  int width = 0;
  int height = 0;

  [[nodiscard]] auto operator<=>(const LineImageKey &) const noexcept = default;
};

struct CachedGlyph {
  std::shared_ptr<ImageData> image; // 空の文字はnullptr
  int left = 0;
  int top = 0;
  int advance = 0;
};

// 本家の文字の間隔
struct TextGrid {
  int wrapWidth = 0;
  bool asterisk = false; // 段落ごとの＊

  [[nodiscard]] bool operator==(const TextGrid &) const = default;
};

// 変更時は再配置
struct FontLook {
  double size = 16.0;                    // 1emのpx(範囲内に補正済み)
  int outline = 0;                       // 0なら縁取りなし
  std::uint32_t outlineColor = 0x000000; // 0xRRGGBB
  bool antialias = false;
  bool bold = false;
  bool italic = false;
  bool underline = false;
  bool strikethrough = false;
  Anchor anchor = Anchor::center;
  std::optional<TextGrid> grid; // なければ通常の配置

  [[nodiscard]] bool operator==(const FontLook &) const = default;
};

// Textはweak_ptrで参照
struct FontState {
  FontState(Layer &layer, std::filesystem::path writtenPath,
            std::filesystem::path sourceDirectory,
            const EmbeddedAsset *embedded, double size);
  ~FontState();

  // アドレスの登録あり
  FontState(const FontState &) = delete;
  FontState &operator=(const FontState &) = delete;

  // 初回のdraw()まで参照禁止(初期化順対策)
  Layer *layer;
  bool layerResolved = false;
  std::weak_ptr<LayerState> layerState;

  // 指定されたパスと記述元
  std::filesystem::path writtenPath;
  std::filesystem::path sourceDirectory;

  const EmbeddedAsset *embedded;  // 未埋め込みならnullptr
  std::unique_ptr<FontFile> file; // 読み込み前はnullptr
  bool loadAttempted = false;

  std::unordered_map<GlyphKey, CachedGlyph, GlyphKeyHash> glyphs;
  std::map<LineImageKey, std::shared_ptr<ImageData>> lineImages;

  // .smooth()中の範囲外あり(描画時に補正)
  double size;
  double outline = 0.0;
  double speed = 0.0;        // 1秒あたりの文字数(0は一括表示)
  double outlineColor = 0.0; // 0xRRGGBB
  bool antialias = false;
  bool bold = false;
  bool italic = false;
  bool underline = false;
  bool strikethrough = false;
  Anchor anchor = Anchor::center;

  bool wrap = false; // FontLookの対象外(幅は文ごとに別)

  std::optional<TextGrid> grid; // あればwrapより優先

  // 前の周期の値(初回のupdate()まで無効)
  bool hasPrevious = false;
  FontLook previous{};

  // 宣言順の変更禁止(上の値を参照)
  Transition sizeTransition;
  Transition outlineTransition;
  Transition speedTransition;
  Transition outlineColorTransition;
};

struct FontAccess {
  [[nodiscard]] static FontState &stateOf(Font &font) { return *font.state_; }
};

// 範囲内に補正済み
[[nodiscard]] FontLook currentLook(const FontState &font);

// 読み込みは1回のみ
bool loadFontFile(FontState &font);

// なければ作成(参照はreleaseUnusedGlyphs()まで有効)
const CachedGlyph &findGlyph(FontState &font, int glyph, double size,
                             const GlyphStyle &style);

// なければ作成
std::shared_ptr<ImageData> findLineImage(FontState &font, int width,
                                         int height);

// 補間用の値の保存
void rememberFontLooks();

// 文の配置の破棄後に限る
void releaseUnusedGlyphs();
} // namespace Teller::Internal
