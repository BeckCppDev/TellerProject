#include <Graphics/ImageState.hpp>
#include <Loop/ClockInternal.hpp>
#include <Text/TextState.hpp>
#include <Units/ColorAccess.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <utility>
#include <vector>

// 文字列を読んで文字を並べ、Windowが描く文字の絵の一覧を作る
namespace Teller::Internal
{
  namespace
  {
    // 大きさごとの行の寸法を使い回す
    // 1つの文に出てくる大きさは数種類なので順に探す
    class MetricsCache
    {
    public:
      explicit MetricsCache(const FontFile& file)
        : file_(file)
      {
      }

      [[nodiscard]] LineMetrics get(double size)
      {
        for (const auto& [cachedSize, metrics] : entries_)
        {
          if (cachedSize == size)
          {
            return metrics;
          }
        }
        entries_.emplace_back(size, file_.lineMetrics(size));
        return entries_.back().second;
      }

    private:
      const FontFile& file_;
      std::vector<std::pair<double, LineMetrics>> entries_;
    };

    // タグのない部分の見た目
    TextStyle baseStyleOf(const FontLook& look)
    {
      TextStyle style;
      style.bold = look.bold;
      style.italic = look.italic;
      style.underline = look.underline;
      style.strikethrough = look.strikethrough;
      style.outline = look.outline;
      style.outlineColor = { look.outlineColor, false };
      style.size = look.size;
      return style;
    }

    // 行の高さを決める大きさを行ごとに返す
    // 文字のない行は、その行を終える改行の大きさを使う
    // lettersは空でないこと
    std::vector<double> lineSizes(const TextScript& script)
    {
      // 負の値はまだ文字がないことを表す
      std::vector<double> sizes(1, -1.0);
      for (std::size_t index = 0; index < script.letters.size(); ++index)
      {
        const double size = script.styles[index].size;
        if (script.letters[index] == U'\n')
        {
          if (sizes.back() < 0.0)
          {
            sizes.back() = size;
          }
          sizes.push_back(-1.0);
          continue;
        }
        sizes.back() = std::max(sizes.back(), size);
      }
      // 改行で終わる文の最後の空の行は、最後の改行の大きさを使う
      if (sizes.back() < 0.0)
      {
        sizes.back() = script.styles.back().size;
      }
      return sizes;
    }

    // まだ出していない文字も含めて並べる
    // 縁取りは送り幅と行の高さを変えないので、縁の有無で文字の位置はずれない
    // 大きさの違う文字は下の基準線でそろえ、行の高さはその行でいちばん大きい文字に合わせる
    TextLayout layOut(FontState& font, const TextScript& script, const FontLook& look)
    {
      TextLayout layout;
      if (script.letters.empty())
      {
        return layout;
      }
      layout.letters.resize(script.letters.size());

      MetricsCache cache(*font.file);

      // 行ごとの基準線を先に決める
      const std::vector<double> sizes = lineSizes(script);
      std::vector<int> baselines;
      int nextTop = 0;
      int lastTop = 0;
      for (const double size : sizes)
      {
        const LineMetrics lineMetrics = cache.get(size);
        lastTop = nextTop;
        baselines.push_back(nextTop + lineMetrics.ascent);
        nextTop += lineMetrics.lineSkip;
      }
      layout.height = lastTop + cache.get(sizes.back()).height;

      // 行のそろえ方は、全ての行の幅が分かってから決める
      std::vector<int> lineWidths;
      std::vector<std::size_t> lineOfLetter(script.letters.size());

      int penX = 0;
      int line = 0;
      int previousGlyph = -1;
      double previousSize = 0.0;

      for (std::size_t index = 0; index < script.letters.size(); ++index)
      {
        const TextStyle& textStyle = script.styles[index];
        const int baseline = baselines[static_cast<std::size_t>(line)];
        LetterPlace& place = layout.letters[index];
        place.x = penX;
        place.y = baseline;
        place.color = textStyle.color;
        place.outlineColor = textStyle.outlineColor;
        lineOfLetter[index] = static_cast<std::size_t>(line);

        const char32_t codepoint = script.letters[index];
        if (codepoint == U'\n')
        {
          lineWidths.push_back(penX);
          penX = 0;
          ++line;
          previousGlyph = -1;
          continue;
        }
        const double size = textStyle.size;

        // 大きさが0の文字は描かず、幅も取らない
        if (!(size > 0.0))
        {
          previousGlyph = -1;
          continue;
        }
        GlyphStyle style;
        style.antialias = look.antialias;
        style.bold = textStyle.bold;
        style.italic = textStyle.italic;

        const int glyph = font.file->glyphIndex(codepoint);

        // 大きさの違う文字の間は詰めない
        if (previousGlyph >= 0 && previousSize == size)
        {
          penX += font.file->kerning(previousGlyph, glyph, size);
          place.x = penX;
        }
        place.size = size;
        const LineMetrics metrics = cache.get(size);

        // この文字の大きさで見た行の上端を、基準線から測る
        const int lineTop = -metrics.ascent;

        // findGlyphの戻り値は、後で別の文字を探してもunordered_mapの仕様で無効にならない
        const CachedGlyph& cached = findGlyph(font, glyph, size, style);
        if (cached.image != nullptr)
        {
          layout.fills.push_back({ cached.image, static_cast<double>(cached.left), static_cast<double>(cached.top), index });
        }
        if (textStyle.outline > 0)
        {
          GlyphStyle ringStyle = style;
          ringStyle.outline = textStyle.outline;
          const CachedGlyph& ring = findGlyph(font, glyph, size, ringStyle);
          if (ring.image != nullptr)
          {
            layout.rings.push_back({ ring.image, static_cast<double>(ring.left), static_cast<double>(ring.top), index });
          }
        }

        // 空白にも線を引く
        if ((textStyle.underline || textStyle.strikethrough) && cached.advance > 0)
        {
          const LineMetrics ringMetrics = textStyle.outline > 0 ? font.file->lineMetrics(size, textStyle.outline) : metrics;
          const auto addLine = [&](int fillTop, int ringTop)
          {
            layout.fills.push_back({ findLineImage(font, cached.advance, metrics.lineThickness), 0.0, static_cast<double>(lineTop + fillTop), index });
            if (textStyle.outline > 0)
            {
              // 縁の分だけ左右にも広げる
              const int ringWidth = cached.advance + 2 * textStyle.outline;
              layout.rings.push_back({ findLineImage(font, ringWidth, ringMetrics.lineThickness), static_cast<double>(-textStyle.outline), static_cast<double>(lineTop + ringTop), index });
            }
          };
          if (textStyle.underline)
          {
            addLine(metrics.underlineTop, ringMetrics.underlineTop);
          }
          if (textStyle.strikethrough)
          {
            addLine(metrics.strikethroughTop, ringMetrics.strikethroughTop);
          }
        }

        penX += cached.advance;
        previousGlyph = glyph;
        previousSize = size;
      }
      lineWidths.push_back(penX);

      const int width = *std::max_element(lineWidths.begin(), lineWidths.end());
      layout.width = width;

      // 各行を寄せ方の横の向きにそろえる
      // 中央にそろえて半端が出るときは左へ寄せ、文字を整数のピクセルに置く
      const double ratioX = anchorRatio(look.anchor).x;
      for (std::size_t index = 0; index < layout.letters.size(); ++index)
      {
        const int lineWidth = lineWidths[lineOfLetter[index]];
        layout.letters[index].x += std::floor((width - lineWidth) * ratioX);
      }
      return layout;
    }

    // 並べ方を探し、なければ文字列を読んで作る
    TextLayoutEntry& entryFor(const TextState& text, const FontLook& look)
    {
      for (const std::unique_ptr<TextLayoutEntry>& entry : text.layouts)
      {
        if (entry->look == look)
        {
          return *entry;
        }
      }
      auto entry = std::make_unique<TextLayoutEntry>();
      entry->look = look;
      entry->script = parseTextMarkup(text.markup, baseStyleOf(look));
      text.layouts.push_back(std::move(entry));
      return *text.layouts.back();
    }

    // 1px単位にそろえる
    double snapToPixel(double value)
    {
      return std::floor(value + 0.5);
    }

    // 文字の描く位置に足すずれで、yは下向き
    struct Offset
    {
      double x = 0.0;
      double y = 0.0;
    };

    // 円と虹色の進み具合を、処理の周期の回数で表す
    // 前の処理の周期から今の処理の周期の間を描くときは、間の小数の値になる
    // 画面上の全ての文でそろう
    double effectTick(double alpha)
    {
      const double tick = static_cast<double>(clockFrames()) - (1.0 - alpha);
      return std::max(tick, 0.0);
    }

    // 本家のhspeedとvspeedと同じく、角度0で右、90度で上へずれる
    void addCircle(const TextCircle& circle, std::size_t letter, double tick, Offset& offset)
    {
      if (!(circle.radius > 0.0))
      {
        return;
      }
      // 精度を保つため1周の中に収める
      const double degrees = std::fmod(circle.turn * tick + circle.letterStep * static_cast<double>(letter), 360.0);
      const double radians = degrees * std::numbers::pi / 180.0;
      offset.x += circle.radius * std::cos(radians);
      offset.y -= circle.radius * std::sin(radians);
    }

    // 残像の1枚分の重ね方
    struct AfterimageLayer
    {
      // -1から1のでたらめな値に掛けるピクセル数
      double reach = 0.0;

      // でたらめなずれの中心を上下へ寄せるピクセル数
      double biasY = 0.0;

      std::uint8_t alpha = 255;
    };

    // 本家のアズリエル登場時の名前の重ね方を、ずれの幅と枚数に合わせて伸び縮みさせる
    // 24px、7枚では本家と同じになる
    AfterimageLayer afterimageLayer(const TextAfterimage& look, int layer)
    {
      AfterimageLayer result;

      // 濃さは千分率
      int permille = 0;
      if (layer < 2)
      {
        // 内側の2枚は、いちばん外側の12分の1だけずれる
        result.reach = look.spread / 12.0;
        permille = layer == 0 ? 900 : 700;

        // 本家は2枚目だけ中心を少し上に寄せている
        if (layer == 1)
        {
          result.biasY = -look.spread / 24.0;
        }
      }
      else
      {
        // 3枚目から外側へ等間隔に広がり、いちばん外側の1枚がspreadになる
        result.reach = look.spread * layer / (look.layers - 1);

        // 濃さは500から100へ等間隔に下がる
        permille = look.layers <= 3 ? 500 : 500 - 400 * (layer - 2) / (look.layers - 3);
      }
      result.alpha = static_cast<std::uint8_t>((permille * 255 + 500) / 1000);
      return result;
    }

    constexpr double rainbowSeconds = 2.0;

    // 赤、黄、緑、水色、青、紫の順に、rainbowSeconds秒で一周する
    std::uint32_t rainbowColor(double tick)
    {
      const int fps = clockFps();
      const double period = rainbowSeconds * static_cast<double>(fps > 0 ? fps : 1);

      // 6区間を255段階ずつ進む
      const double position = std::fmod(tick, period) / period * 6.0 * 255.0;
      const int section = std::clamp(static_cast<int>(position / 255.0), 0, 5);
      const auto rising = static_cast<std::uint32_t>(std::clamp(std::lround(position - section * 255.0), 0L, 255L));
      const std::uint32_t falling = 255 - rising;

      std::uint32_t r = 0;
      std::uint32_t g = 0;
      std::uint32_t b = 0;
      switch (section)
      {
        case 0:
          r = 255;
          g = rising;
          break;
        case 1:
          r = falling;
          g = 255;
          break;
        case 2:
          g = 255;
          b = rising;
          break;
        case 3:
          g = falling;
          b = 255;
          break;
        case 4:
          r = rising;
          b = 255;
          break;
        default:
          r = 255;
          b = falling;
          break;
      }
      return (r << 16) | (g << 8) | b;
    }

    // 補間した、1文字の原点と大きさ
    struct LetterAt
    {
      double x;
      double y;

      // 今の大きさに対する補間した大きさの割合で、大きさを変えていなければ1
      double scale;

      std::uint32_t outlineRgb;
    };
  }

  const TextScript& scriptFor(const TextState& text, const FontLook& look)
  {
    return entryFor(text, look).script;
  }

  const TextLayout* layoutFor(const TextState& text, FontState& font, const FontLook& look)
  {
    if (font.file == nullptr)
    {
      return nullptr;
    }
    TextLayoutEntry& entry = entryFor(text, look);
    if (!entry.layout)
    {
      entry.layout = layOut(font, entry.script, look);
    }
    return &*entry.layout;
  }

  // フォントの設定が変わったときは、前の並べ方と今の並べ方の間を文字ごとに補間する
  std::optional<TextLook> lookAt(const DrawnTextState& drawn, double alpha)
  {
    const TextState& text = *drawn.owner;
    const std::shared_ptr<FontState> font = text.fontState.lock();
    if (font == nullptr || font->file == nullptr)
    {
      return std::nullopt;
    }
    const FontLook nowLook = currentLook(*font);
    const TextLayout* now = layoutFor(text, *font, nowLook);

    TextLook look;
    look.x = drawn.x;
    look.y = drawn.y;
    look.width = now->width;
    look.height = now->height;
    look.anchor = nowLook.anchor;
    look.now = now;
    look.script = &scriptFor(text, nowLook);
    look.alpha = alpha;

    // その周期にdraw()したものは、前の値がないので今の値で描く
    if (!drawn.hasPrevious)
    {
      return look;
    }
    look.x = interpolate(drawn.previousX, drawn.x, alpha);
    look.y = interpolate(drawn.previousY, drawn.y, alpha);

    // 寄せ方は途中の値に意味がないので、変わったときは今の並べ方のまま描く
    if (!font->hasPrevious || font->previous == nowLook || font->previous.anchor != nowLook.anchor)
    {
      return look;
    }
    const TextLayout* previous = layoutFor(text, *font, font->previous);
    if (previous->letters.size() != now->letters.size())
    {
      return look;
    }
    look.previous = previous;
    look.width = interpolate(previous->width, now->width, alpha);
    look.height = interpolate(previous->height, now->height, alpha);
    return look;
  }

  std::vector<GlyphQuad> glyphQuads(const TextToRender& text, double centerX, double centerY)
  {
    const DrawnTextState& drawn = *text.drawn;
    const TextLook& look = text.look;
    const TextLayout& now = *look.now;
    const TextScript& script = *look.script;

    // 画面の座標はyが下向き
    const AnchorRatio ratio = anchorRatio(look.anchor);
    const double boxLeft = centerX + look.x - ratio.x * look.width;
    const double boxTop = centerY - look.y - ratio.y * look.height;

    const double tick = effectTick(look.alpha);
    const std::uint32_t rainbow = rainbowColor(tick);

    // 前の並べ方があるときは、文字ごとに原点と大きさと縁の色を補間する
    std::vector<LetterAt> letters(now.letters.size());
    for (std::size_t index = 0; index < now.letters.size(); ++index)
    {
      const LetterPlace& place = now.letters[index];
      LetterAt& at = letters[index];
      at = { place.x, place.y, 1.0, place.outlineColor.rgb };
      if (look.previous == nullptr)
      {
        continue;
      }
      const LetterPlace& previous = look.previous->letters[index];
      at.x = interpolate(previous.x, place.x, look.alpha);
      at.y = interpolate(previous.y, place.y, look.alpha);
      if (place.size > 0.0)
      {
        at.scale = interpolate(previous.size, place.size, look.alpha) / place.size;
      }
      at.outlineRgb = static_cast<std::uint32_t>(mixRgb(previous.outlineColor.rgb, place.outlineColor.rgb, look.alpha));
    }

    // [shake]、[circle]、[bubble]のずれを足し合わせる
    // 縁取り、下線、取り消し線も、元の文字と同じだけずれる
    const auto motion = [&](std::size_t letter)
    {
      Offset offset;
      const TextStyle& style = script.styles[letter];
      if (style.shake > 0.0 && letter * 2 + 1 < drawn.shakeOffsets.size())
      {
        offset.x += drawn.shakeOffsets[letter * 2];
        offset.y += drawn.shakeOffsets[letter * 2 + 1];
      }
      addCircle(style.circle, letter, tick, offset);
      addCircle(style.bubble, letter, tick, offset);
      return offset;
    };

    std::vector<GlyphQuad> quads;

    // ずれは1px単位に丸める
    const auto addQuad = [&](const PlacedGlyph& glyph, bool ring, const Offset& offset, std::uint8_t alpha)
    {
      const LetterAt& at = letters[glyph.letter];
      const LetterPlace& place = now.letters[glyph.letter];
      const TextColor& color = ring ? place.outlineColor : place.color;
      std::uint32_t rgb = ring ? at.outlineRgb : color.rgb;
      if (color.rainbow)
      {
        rgb = rainbow;
      }
      quads.push_back({
        .image = glyph.image.get(),
        .left = static_cast<float>(snapToPixel(boxLeft + at.x + glyph.offsetX * at.scale) + snapToPixel(offset.x)),
        .top = static_cast<float>(snapToPixel(boxTop + at.y + glyph.offsetY * at.scale) + snapToPixel(offset.y)),
        .width = static_cast<float>(snapToPixel(glyph.image->surface->w * at.scale)),
        .height = static_cast<float>(snapToPixel(glyph.image->surface->h * at.scale)),
        .rgb = rgb,
        .alpha = alpha,
      });
    };

    const auto addAll = [&](const std::vector<PlacedGlyph>& glyphs, bool ring)
    {
      int layers = 0;
      for (const PlacedGlyph& glyph : glyphs)
      {
        if (glyph.letter >= drawn.revealed)
        {
          continue;
        }
        // 残像のある文字は、残像のない文字を全て描いた後に重ねる
        const int letterLayers = script.styles[glyph.letter].afterimage.layers;
        if (letterLayers > 0)
        {
          layers = std::max(layers, letterLayers);
          continue;
        }
        addQuad(glyph, ring, motion(glyph.letter), 255);
      }

      // 本家と同じく、1枚目を全ての文字で描いてから次の1枚を重ねる
      for (int layer = 0; layer < layers; ++layer)
      {
        const auto layerIndex = static_cast<std::size_t>(layer);
        const double randomX = layerIndex * 2 + 1 < drawn.afterimageOffsets.size() ? drawn.afterimageOffsets[layerIndex * 2] : 0.0;
        const double randomY = layerIndex * 2 + 1 < drawn.afterimageOffsets.size() ? drawn.afterimageOffsets[layerIndex * 2 + 1] : 0.0;
        for (const PlacedGlyph& glyph : glyphs)
        {
          if (glyph.letter >= drawn.revealed)
          {
            continue;
          }
          const TextAfterimage& afterimage = script.styles[glyph.letter].afterimage;
          if (layer >= afterimage.layers)
          {
            continue;
          }
          const AfterimageLayer shape = afterimageLayer(afterimage, layer);
          Offset offset = motion(glyph.letter);
          offset.x += shape.reach * randomX;
          offset.y += shape.reach * randomY + shape.biasY;
          addQuad(glyph, ring, offset, shape.alpha);
        }
      }
    };
    addAll(now.rings, true);
    addAll(now.fills, false);
    return quads;
  }
}
