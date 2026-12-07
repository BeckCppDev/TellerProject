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

namespace Teller::Internal
{
  namespace
  {
    // 受け付けない値を渡されたときに使う
    // コンストラクタの既定の引数と揃える
    constexpr double fallbackSize = 16.0;

    // グローバルのフォントとWindowのデストラクタから呼ばれるので、破棄順に左右されないよう解放しない
    std::vector<FontState*>& fonts()
    {
      static auto* instance = new std::vector<FontState*>;
      return *instance;
    }

    // warnedは呼び出し元の関数ごとに持たせ、理由ごとに1回だけ警告する
    void warnNotFinite([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] double value)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Font: %s() needs a finite number, but %g was given, so nothing is changed", function, value);
#endif
    }

    void warnOutOfRange([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] const char* range, [[maybe_unused]] double value)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Font: %s() needs %s, but %g was given, so nothing is changed", function, range, value);
#endif
    }

    // 1つのセッターが受け付ける値の範囲と、警告を出したか
    struct RealSetter
    {
      const char* name;

      // 警告の文に入れる範囲の説明
      const char* range;

      double lowest;
      double highest;

      // falseならlowestちょうどを受け付けない
      bool includesLowest;

      bool notFiniteWarned = false;
      bool outOfRangeWarned = false;
    };

    RealSetter sizeSetter{ "setSize", "a value greater than 0 and up to 1000", 0.0, maxFontSize, false };
    RealSetter speedSetter{ "setSpeed", "a value greater than 0", 0.0, std::numeric_limits<double>::infinity(), false };
    RealSetter outlineSetter{ "setOutline", "a value from 0 to 1000", 0.0, static_cast<double>(maxOutline), true };

    // 使えない値は警告を出してfalseを返す
    bool acceptsValue(RealSetter& setter, double value)
    {
      if (!std::isfinite(value))
      {
        warnNotFinite(setter.notFiniteWarned, setter.name, value);
        return false;
      }
      const bool aboveLowest = setter.includesLowest ? value >= setter.lowest : value > setter.lowest;
      if (!aboveLowest || value > setter.highest)
      {
        warnOutOfRange(setter.outOfRangeWarned, setter.name, setter.range, value);
        return false;
      }
      return true;
    }

    Change noChange()
    {
      return Change(std::vector<Transition*>{}, 0.0);
    }

    Transition::Handlers valueHandlers(double& value)
    {
      return {
        .read = [&value]
        {
          return value;
        },
        .apply = [&value](double applied)
        {
          value = applied;
        },
        .canSmooth = []
        {
          return true;
        },
      };
    }

    // 一度に全部出している(速さが0の)ときは、途中の速さに意味がないので時間をかけずに反映する
    Transition::Handlers speedHandlers(double& speed)
    {
      Transition::Handlers handlers = valueHandlers(speed);
      handlers.canSmooth = [&speed]
      {
        return speed > 0.0;
      };
      return handlers;
    }

    Transition::Handlers colorHandlers(double& rgb)
    {
      Transition::Handlers handlers = valueHandlers(rgb);
      handlers.mix = mixRgb;
      return handlers;
    }

    double validSize(double size)
    {
      if (std::isfinite(size) && size > 0.0 && size <= maxFontSize)
      {
        return size;
      }
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Font: the size needs a value greater than 0 and up to 1000, but %g was given, so 16 is used", size);
      }
#endif
      return fallbackSize;
    }

    // 濃さを透明度にした白い絵を作り、色は描くときに掛ける
    std::shared_ptr<ImageData> makeAlphaImage(const unsigned char* alpha, int width, int height)
    {
      if (width <= 0 || height <= 0)
      {
        return nullptr;
      }
      SDL_Surface* surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
      if (surface == nullptr)
      {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Teller::Font: SDL_CreateSurface failed: %s", SDL_GetError());
        return nullptr;
      }
      for (int y = 0; y < height; ++y)
      {
        auto* row = static_cast<unsigned char*>(surface->pixels) + static_cast<std::ptrdiff_t>(y) * surface->pitch;
        for (int x = 0; x < width; ++x)
        {
          unsigned char* pixel = row + static_cast<std::ptrdiff_t>(x) * 4;
          pixel[0] = 255;
          pixel[1] = 255;
          pixel[2] = 255;
          pixel[3] = alpha == nullptr ? 255 : alpha[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
        }
      }

      auto image = std::make_shared<ImageData>(std::filesystem::path(), std::filesystem::path());
      image->surface = surface;
      image->loadAttempted = true;
      return image;
    }
  }

  FontState::FontState(Layer& layer, std::filesystem::path writtenPath, std::filesystem::path sourceDirectory, double size)
    : layer(&layer)
    , writtenPath(std::move(writtenPath))
    , sourceDirectory(std::move(sourceDirectory))
    , size(size)
    , sizeTransition(valueHandlers(this->size))
    , outlineTransition(valueHandlers(outline))
    , speedTransition(speedHandlers(speed))
    , outlineColorTransition(colorHandlers(outlineColor))
  {
    fonts().push_back(this);
  }

  FontState::~FontState()
  {
    std::erase(fonts(), this);
  }

  FontLook currentLook(const FontState& font)
  {
    return {
      .size = clampFontSize(font.size),
      // 縁の太さは小数が意味を持たないので0の方向へ切り捨てる
      .outline = static_cast<int>(std::clamp(font.outline, 0.0, static_cast<double>(maxOutline))),
      .outlineColor = static_cast<std::uint32_t>(font.outlineColor),
      .antialias = font.antialias,
      .bold = font.bold,
      .italic = font.italic,
      .underline = font.underline,
      .strikethrough = font.strikethrough,
      .anchor = font.anchor,
    };
  }

  bool loadFontFile(FontState& font)
  {
    if (font.file != nullptr)
    {
      return true;
    }
    if (font.loadAttempted)
    {
      return false;
    }
    font.loadAttempted = true;

    const std::string resolved = resolveAssetPath(font.writtenPath, font.sourceDirectory);
    std::size_t size = 0;
    void* bytes = SDL_LoadFile(resolved.c_str(), &size);
    if (bytes == nullptr)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: draw() failed to load %s: %s", resolved.c_str(), SDL_GetError());
      }
#endif
      return false;
    }
    const auto* begin = static_cast<const unsigned char*>(bytes);
    std::vector<unsigned char> copied(begin, begin + size);
    SDL_free(bytes);

    font.file = FontFile::open(std::move(copied));
    if (font.file == nullptr)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: draw() failed because %s is not a TrueType or OpenType font", resolved.c_str());
      }
#endif
      return false;
    }
    return true;
  }

  const CachedGlyph& findGlyph(FontState& font, int glyph, double size, const GlyphStyle& style)
  {
    const GlyphKey key{ glyph, size, style };
    if (const auto found = font.glyphs.find(key); found != font.glyphs.end())
    {
      return found->second;
    }

    const GlyphBitmap bitmap = font.file->render(glyph, size, style);
    CachedGlyph cached;
    cached.image = makeAlphaImage(bitmap.alpha.data(), bitmap.width, bitmap.height);
    cached.left = bitmap.left;
    cached.top = bitmap.top;
    cached.advance = bitmap.advance;
    return font.glyphs.emplace(key, std::move(cached)).first->second;
  }

  std::shared_ptr<ImageData> findLineImage(FontState& font, int width, int height)
  {
    const LineImageKey key{ width, height };
    if (const auto found = font.lineImages.find(key); found != font.lineImages.end())
    {
      return found->second;
    }
    std::shared_ptr<ImageData> image = makeAlphaImage(nullptr, width, height);
    font.lineImages.emplace(key, image);
    return image;
  }

  void rememberFontLooks()
  {
    for (FontState* font : fonts())
    {
      font->previous = currentLook(*font);
      font->hasPrevious = true;
    }
  }

  // 絵を持っているのがこの一覧だけなら、どの文の並べ方も使っていない
  // 何も描かない文字の記録は小さいが、大きさごとに増えるので一緒に捨てる
  void releaseUnusedGlyphs()
  {
    for (FontState* font : fonts())
    {
      std::erase_if(font->glyphs, [](const auto& entry)
      {
        return entry.second.image == nullptr || entry.second.image.use_count() == 1;
      });
      std::erase_if(font->lineImages, [](const auto& entry)
      {
        return entry.second == nullptr || entry.second.use_count() == 1;
      });
    }
  }
}

namespace Teller
{
  // グローバル変数の初期化から呼ばれるので、層の中身とファイルには触れない
  Font::Font(Layer& layer, AssetPath path, Pixels size)
    : state_(std::make_shared<Internal::FontState>(layer, Internal::toPath(path.path()), Internal::toPath(path.location().file_name()).parent_path(), Internal::validSize(size.value())))
  {
  }

  Font::~Font() = default;

  double Font::getSize() const
  {
    return state_->size;
  }

  Change Font::setSize(Pixels size)
  {
    if (!Internal::acceptsValue(Internal::sizeSetter, size.value()))
    {
      return Internal::noChange();
    }
    return Change(state_->sizeTransition, size.value());
  }

  double Font::getSpeed() const
  {
    return state_->speed;
  }

  Change Font::setSpeed(LettersPerSecond speed)
  {
    if (!Internal::acceptsValue(Internal::speedSetter, speed.value()))
    {
      return Internal::noChange();
    }
    return Change(state_->speedTransition, speed.value());
  }

  void Font::setSpeed(Instant)
  {
    state_->speedTransition.setNow(0.0);
  }

  int Font::getOutline() const
  {
    return static_cast<int>(state_->outline);
  }

  Change Font::setOutline(Pixels thickness)
  {
    // 小数が意味を持たないので、0の方向へ切り捨ててから範囲を調べる(-0.5は0になる)
    const double truncated = std::trunc(thickness.value());
    if (!Internal::acceptsValue(Internal::outlineSetter, std::isfinite(thickness.value()) ? truncated : thickness.value()))
    {
      return Internal::noChange();
    }
    return Change(state_->outlineTransition, truncated);
  }

  Color Font::getOutlineColor() const
  {
    return Internal::ColorAccess::fromRgb(static_cast<std::uint32_t>(state_->outlineColor));
  }

  Change Font::setOutlineColor(Color color)
  {
    return Change(state_->outlineColorTransition, static_cast<double>(Internal::ColorAccess::toRgb(color)));
  }

  bool Font::isAntialias() const
  {
    return state_->antialias;
  }

  void Font::setAntialias(bool antialias)
  {
    state_->antialias = antialias;
  }

  bool Font::isBold() const
  {
    return state_->bold;
  }

  void Font::setBold(bool bold)
  {
    state_->bold = bold;
  }

  bool Font::isItalic() const
  {
    return state_->italic;
  }

  void Font::setItalic(bool italic)
  {
    state_->italic = italic;
  }

  bool Font::isUnderline() const
  {
    return state_->underline;
  }

  void Font::setUnderline(bool underline)
  {
    state_->underline = underline;
  }

  bool Font::isStrikethrough() const
  {
    return state_->strikethrough;
  }

  void Font::setStrikethrough(bool strikethrough)
  {
    state_->strikethrough = strikethrough;
  }

  Anchor Font::getAnchor() const
  {
    return state_->anchor;
  }

  void Font::setAnchor(Anchor anchor)
  {
    state_->anchor = anchor;
  }

  bool Font::isWrap() const
  {
    return state_->wrap;
  }

  void Font::setWrap(bool wrap)
  {
    state_->wrap = wrap;
  }
}
