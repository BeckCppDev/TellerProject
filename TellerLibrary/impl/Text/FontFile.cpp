#include <Text/FontFile.hpp>

#include <cmath>
#include <cstdlib>
#include <limits>
#include <utility>

#define STBTT_STATIC // 利用者のstb_truetypeとの衝突回避
#define STB_TRUETYPE_IMPLEMENTATION

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4505)
#endif

#include <stb/stb_truetype.h>

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#pragma warning(disable : 4505) // C4505はファイル末尾で発生
#endif

namespace Teller::Internal {
namespace {
constexpr float italicSlant = 0x366A / 65536.0f; // SDL3_ttfと同じ傾き

int ceilPx(float value) { return static_cast<int>(std::ceil(value)); }

int floorPx(float value) { return static_cast<int>(std::floor(value)); }

// FreeTypeと同じ丸め
int unitsToPixels(const stbtt_fontinfo &info, int units, double size) {
  const long long unitsPerEm = ttUSHORT(info.data + info.head + 18);
  if (unitsPerEm == 0) {
    return 0;
  }
  const long long scale =
      std::llround(size * 64.0 * 65536.0 / static_cast<double>(unitsPerEm));
  const long long magnitude =
      (std::llabs(static_cast<long long>(units)) * scale + 0x8000) >> 16;
  const long long value = units < 0 ? -magnitude : magnitude;
  return static_cast<int>((value + 32) >> 6);
}
} // namespace

struct FontFile::Impl {
  std::vector<unsigned char> bytes; // infoから参照
  stbtt_fontinfo info{};

  [[nodiscard]] float scale(double size) const {
    return stbtt_ScaleForMappingEmToPixels(&info, static_cast<float>(size));
  }
};

FontFile::FontFile(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

FontFile::~FontFile() = default;

std::unique_ptr<FontFile> FontFile::open(std::vector<unsigned char> bytes) {
  if (bytes.size() < 12) { // ヘッダー不足
    return nullptr;
  }

  auto impl = std::make_unique<Impl>();
  impl->bytes = std::move(bytes);
  const int offset = stbtt_GetFontOffsetForIndex(impl->bytes.data(), 0);
  if (offset < 0 ||
      stbtt_InitFont(&impl->info, impl->bytes.data(), offset) == 0) {
    return nullptr;
  }
  return std::unique_ptr<FontFile>(new FontFile(std::move(impl)));
}

int FontFile::glyphIndex(char32_t codepoint) const {
  return stbtt_FindGlyphIndex(&impl_->info, static_cast<int>(codepoint));
}

bool FontFile::isFamily(std::string_view name) const {
  int length = 0;
  const char *family =
      stbtt_GetFontNameString(&impl_->info, &length, STBTT_PLATFORM_ID_MAC,
                              STBTT_MAC_EID_ROMAN, STBTT_MAC_LANG_ENGLISH, 1);
  return family != nullptr &&
         std::string_view(family, static_cast<std::size_t>(length)) == name;
}

int FontFile::kerning(int leftGlyph, int rightGlyph, double size) const {
  const int units =
      stbtt_GetGlyphKernAdvance(&impl_->info, leftGlyph, rightGlyph);
  return unitsToPixels(impl_->info, units, size);
}

LineMetrics FontFile::lineMetrics(double size, int outline) const {
  const float scale = impl_->scale(size);
  int ascent = 0;
  int descent = 0;
  int lineGap = 0;
  stbtt_GetFontVMetrics(&impl_->info, &ascent, &descent, &lineGap);

  LineMetrics metrics;
  metrics.ascent = ceilPx(static_cast<float>(ascent) * scale);
  metrics.descent = ceilPx(static_cast<float>(descent) * scale);
  metrics.height = ceilPx(static_cast<float>(ascent - descent) * scale);
  metrics.lineSkip =
      ceilPx(static_cast<float>(ascent - descent + lineGap) * scale);

  // FreeTypeと同じ位置の補正
  int underlinePosition = 0;
  int underlineThickness = 0;
  stbtt_GetUnderlineMetrics(&impl_->info, &underlinePosition,
                            &underlineThickness);
  underlinePosition -= underlineThickness / 2;
  const int underlineOffset =
      floorPx(static_cast<float>(underlinePosition) * scale);
  metrics.lineThickness =
      floorPx(static_cast<float>(underlineThickness) * scale);
  if (metrics.lineThickness < 1) {
    metrics.lineThickness = 1;
  }

  metrics.underlineTop = metrics.ascent - underlineOffset - 1;
  metrics.strikethroughTop = metrics.height / 2;

  if (outline > 0) {
    metrics.lineThickness += 2 * outline;
    metrics.underlineTop -= outline;
    metrics.strikethroughTop -= outline;
  }
  if (metrics.underlineTop < 0) {
    metrics.underlineTop = 0;
  }
  if (metrics.strikethroughTop < 0) {
    metrics.strikethroughTop = 0;
  }
  return metrics;
}

GlyphBitmap FontFile::render(int glyph, double size,
                             const GlyphStyle &style) const {
  stbtt_style stbStyle{};
  stbStyle.mono = style.antialias ? 0 : 1;
  stbStyle.slant = style.italic ? italicSlant : 0.0f;
  stbStyle.outline = static_cast<float>(style.outline);

  // SDL3_ttfと同じ太さ
  const int embolden = style.bold ? static_cast<int>(size / 10.0) : 0;
  stbStyle.embolden = embolden;

  GlyphBitmap result;
  unsigned char *pixels = nullptr;

  result.advance = -1; // ビットマップなしなら負
  if (size == std::floor(size) &&
      size <= static_cast<double>((std::numeric_limits<int>::max)())) {
    pixels = stbtt_GetGlyphEmbeddedBitmapStyled(
        &impl_->info, static_cast<int>(size), glyph, &stbStyle, &result.width,
        &result.height, &result.left, &result.top, &result.advance);
  }
  if (result.advance < 0) {
    const float scale = impl_->scale(size);
    int advanceWidth = 0;
    int leftSideBearing = 0;
    stbtt_GetGlyphHMetrics(&impl_->info, glyph, &advanceWidth,
                           &leftSideBearing);
    result.advance = unitsToPixels(impl_->info, advanceWidth, size);
    pixels = stbtt_GetGlyphBitmapStyled(
        &impl_->info, scale, scale, glyph, &stbStyle, &result.width,
        &result.height, &result.left, &result.top);
  }
  result.advance += embolden;

  if (pixels != nullptr) {
    result.alpha.assign(pixels,
                        pixels + static_cast<std::size_t>(result.width) *
                                     static_cast<std::size_t>(result.height));
    stbtt_FreeBitmap(pixels, nullptr);
  } else {
    result.width = 0;
    result.height = 0;
  }
  return result;
}
} // namespace Teller::Internal
