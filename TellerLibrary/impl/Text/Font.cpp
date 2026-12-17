#include <Teller/Text/Font.hpp>

#include <Asset/AssetFiles.hpp>
#include <Text/FontState.hpp>
#include <Text/TextMarkup.hpp>
#include <Units/ColorAccess.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace Teller::Internal {
namespace {
constexpr double fallbackSize = 16.0; // コンストラクタの既定値と同じ

// 破棄順対策
std::vector<FontState *> &fonts() {
  static auto *instance = new std::vector<FontState *>;
  return *instance;
}

void warnNotFinite([[maybe_unused]] bool &warned,
                   [[maybe_unused]] const char *function,
                   [[maybe_unused]] double value) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Font: %s(%g) is invalid",
              function, value);
#endif
}

void warnOutOfRange([[maybe_unused]] bool &warned,
                    [[maybe_unused]] const char *function,
                    [[maybe_unused]] const char *range,
                    [[maybe_unused]] double value) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Font: %s(%g) needs %s",
              function, value, range);
#endif
}

struct RealSetter {
  const char *name;
  const char *range; // 警告の表示用
  double lowest;
  double highest;
  bool includesLowest;

  bool notFiniteWarned = false;
  bool outOfRangeWarned = false;
};

RealSetter sizeSetter{"setSize", "more than 0, up to 1000", 0.0, maxFontSize,
                      false};
RealSetter speedSetter{"setSpeed", "more than 0", 0.0,
                       std::numeric_limits<double>::infinity(), false};
RealSetter outlineSetter{"setOutline", "0 to 1000", 0.0,
                         static_cast<double>(maxOutline), true};

// 範囲外は警告して端の値に変更(下限を含まない設定はfalse)
bool clampValue(RealSetter &setter, double &value) {
  if (!std::isfinite(value)) {
    warnNotFinite(setter.notFiniteWarned, setter.name, value);
    return false;
  }
  const bool aboveLowest =
      setter.includesLowest ? value >= setter.lowest : value > setter.lowest;
  if (!aboveLowest || value > setter.highest) {
    warnOutOfRange(setter.outOfRangeWarned, setter.name, setter.range, value);
    if (!setter.includesLowest) {
      return false;
    }
    value = std::clamp(value, setter.lowest, setter.highest);
  }
  return true;
}

Change noChange() { return Change(std::vector<Transition *>{}, 0.0); }

Transition::Handlers valueHandlers(double &value) {
  return {
      .read = [&value] { return value; },
      .apply = [&value](double applied) { value = applied; },
      .canSmooth = [] { return true; },
  };
}

// 速さが0なら即時反映
Transition::Handlers speedHandlers(double &speed) {
  Transition::Handlers handlers = valueHandlers(speed);
  handlers.canSmooth = [&speed] { return speed > 0.0; };
  return handlers;
}

Transition::Handlers colorHandlers(double &rgb) {
  Transition::Handlers handlers = valueHandlers(rgb);
  handlers.mix = mixRgb;
  return handlers;
}

double validSize(double size) {
  if (std::isfinite(size) && size > 0.0 && size <= maxFontSize) {
    return size;
  }
#ifndef NDEBUG
  static bool warned = false;
  if (!warned) {
    warned = true;
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                "Teller::Font: size %g needs more than 0, up to 1000", size);
  }
#endif
  return fallbackSize;
}

// 白の画像(色は描画時に乗算)
std::shared_ptr<ImageData> makeAlphaImage(const unsigned char *alpha, int width,
                                          int height) {
  if (width <= 0 || height <= 0) {
    return nullptr;
  }
  SDL_Surface *surface =
      SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
  if (surface == nullptr) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "Teller::Font: SDL_CreateSurface failed: %s", SDL_GetError());
    return nullptr;
  }
  for (int y = 0; y < height; ++y) {
    auto *row = static_cast<unsigned char *>(surface->pixels) +
                static_cast<std::ptrdiff_t>(y) * surface->pitch;
    for (int x = 0; x < width; ++x) {
      unsigned char *pixel = row + static_cast<std::ptrdiff_t>(x) * 4;
      pixel[0] = 255;
      pixel[1] = 255;
      pixel[2] = 255;
      pixel[3] = alpha == nullptr ? 255
                                  : alpha[static_cast<std::size_t>(y) *
                                              static_cast<std::size_t>(width) +
                                          static_cast<std::size_t>(x)];
    }
  }

  auto image = std::make_shared<ImageData>(std::filesystem::path(),
                                           std::filesystem::path(), nullptr);
  image->surface = surface;
  image->loadAttempted = true;
  return image;
}
} // namespace

FontState::FontState(Layer &layer, std::filesystem::path writtenPath,
                     std::filesystem::path sourceDirectory,
                     const EmbeddedAsset *embedded, double size)
    : layer(&layer), writtenPath(std::move(writtenPath)),
      sourceDirectory(std::move(sourceDirectory)), embedded(embedded),
      size(size), sizeTransition(valueHandlers(this->size)),
      outlineTransition(valueHandlers(outline)),
      speedTransition(speedHandlers(speed)),
      outlineColorTransition(colorHandlers(outlineColor)) {
  fonts().push_back(this);
}

FontState::~FontState() { std::erase(fonts(), this); }

FontLook currentLook(const FontState &font) {
  return {
      .size = clampFontSize(font.size),
      .outline = static_cast<int>(
          std::clamp(font.outline, 0.0, static_cast<double>(maxOutline))),
      .outlineColor = static_cast<std::uint32_t>(font.outlineColor),
      .antialias = font.antialias,
      .bold = font.bold,
      .italic = font.italic,
      .underline = font.underline,
      .strikethrough = font.strikethrough,
      .anchor = font.anchor,
      .grid = font.grid,
  };
}

bool loadFontFile(FontState &font) {
  if (font.file != nullptr) {
    return true;
  }
  if (font.loadAttempted) {
    return false;
  }
  font.loadAttempted = true;

  std::string resolved;
  SDL_IOStream *stream = openAsset(font.embedded, font.writtenPath,
                                   font.sourceDirectory, resolved);
  std::size_t size = 0;
  void *bytes =
      stream == nullptr ? nullptr : SDL_LoadFile_IO(stream, &size, true);
  if (bytes == nullptr) {
    warnLoadFailed("Teller::Text", resolved, SDL_GetError());
    return false;
  }
  const auto *begin = static_cast<const unsigned char *>(bytes);
  std::vector<unsigned char> copied(begin, begin + size);
  SDL_free(bytes);

  font.file = FontFile::open(std::move(copied));
  if (font.file == nullptr) {
    warnLoadFailed("Teller::Text", resolved, "not TrueType or OpenType");
    return false;
  }
  return true;
}

const CachedGlyph &findGlyph(FontState &font, int glyph, double size,
                             const GlyphStyle &style) {
  const GlyphKey key{glyph, size, style};
  if (const auto found = font.glyphs.find(key); found != font.glyphs.end()) {
    return found->second;
  }

  const GlyphBitmap bitmap = font.file->render(glyph, size, style);
  CachedGlyph cached;
  cached.image =
      makeAlphaImage(bitmap.alpha.data(), bitmap.width, bitmap.height);
  cached.left = bitmap.left;
  cached.top = bitmap.top;
  cached.advance = bitmap.advance;
  return font.glyphs.emplace(key, std::move(cached)).first->second;
}

std::shared_ptr<ImageData> findLineImage(FontState &font, int width,
                                         int height) {
  const LineImageKey key{width, height};
  if (const auto found = font.lineImages.find(key);
      found != font.lineImages.end()) {
    return found->second;
  }
  std::shared_ptr<ImageData> image = makeAlphaImage(nullptr, width, height);
  font.lineImages.emplace(key, image);
  return image;
}

void rememberFontLooks() {
  for (FontState *font : fonts()) {
    font->previous = currentLook(*font);
    font->hasPrevious = true;
  }
}

// 未使用の判定は参照数
void releaseUnusedGlyphs() {
  for (FontState *font : fonts()) {
    std::erase_if(font->glyphs, [](const auto &entry) {
      return entry.second.image == nullptr ||
             entry.second.image.use_count() == 1;
    });
    std::erase_if(font->lineImages, [](const auto &entry) {
      return entry.second == nullptr || entry.second.use_count() == 1;
    });
  }
}
} // namespace Teller::Internal

namespace Teller {
// layerとファイルの参照禁止(初期化順対策)
Font::Font(Layer &layer, AssetPath path, Pixels size)
    : state_(std::make_shared<Internal::FontState>(
          layer, Internal::toPath(path.path()),
          Internal::toPath(path.location().file_name()).parent_path(),
          path.embedded(), Internal::validSize(size.value()))) {}

Font::~Font() = default;

double Font::getSize() const { return state_->size; }

Change Font::setSize(Pixels size) {
  double px = size.value();
  if (!Internal::clampValue(Internal::sizeSetter, px)) {
    return Internal::noChange();
  }
  return Change(state_->sizeTransition, px);
}

double Font::getSpeed() const { return state_->speed; }

Change Font::setSpeed(LettersPerSecond speed) {
  double perSecond = speed.value();
  if (!Internal::clampValue(Internal::speedSetter, perSecond)) {
    return Internal::noChange();
  }
  return Change(state_->speedTransition, perSecond);
}

void Font::setSpeed(Instant) { state_->speedTransition.setNow(0.0); }

int Font::getOutline() const { return static_cast<int>(state_->outline); }

Change Font::setOutline(Pixels thickness) {
  double px = std::trunc(thickness.value()); // -0.5は0
  if (!Internal::clampValue(Internal::outlineSetter, px)) {
    return Internal::noChange();
  }
  return Change(state_->outlineTransition, px);
}

Color Font::getOutlineColor() const {
  return Internal::ColorAccess::fromRgb(
      static_cast<std::uint32_t>(state_->outlineColor));
}

Change Font::setOutlineColor(Color color) {
  return Change(state_->outlineColorTransition,
                static_cast<double>(Internal::ColorAccess::toRgb(color)));
}

bool Font::isAntialias() const { return state_->antialias; }

void Font::setAntialias(bool antialias) { state_->antialias = antialias; }

bool Font::isBold() const { return state_->bold; }

void Font::setBold(bool bold) { state_->bold = bold; }

bool Font::isItalic() const { return state_->italic; }

void Font::setItalic(bool italic) { state_->italic = italic; }

bool Font::isUnderline() const { return state_->underline; }

void Font::setUnderline(bool underline) { state_->underline = underline; }

bool Font::isStrikethrough() const { return state_->strikethrough; }

void Font::setStrikethrough(bool strikethrough) {
  state_->strikethrough = strikethrough;
}

Anchor Font::getAnchor() const { return state_->anchor; }

void Font::setAnchor(Anchor anchor) { state_->anchor = anchor; }

bool Font::isWrap() const { return state_->wrap; }

void Font::setWrap(bool wrap) { state_->wrap = wrap; }
} // namespace Teller
