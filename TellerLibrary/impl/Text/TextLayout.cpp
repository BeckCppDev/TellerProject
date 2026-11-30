#include <Graphics/ImageState.hpp>
#include <Graphics/LayerState.hpp>
#include <Loop/ClockInternal.hpp>
#include <Text/TextState.hpp>
#include <Units/ColorAccess.hpp>
#include <Window/WindowInternal.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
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

    GlyphStyle glyphStyleOf(const FontLook& look, const TextStyle& textStyle)
    {
      GlyphStyle style;
      style.antialias = look.antialias;
      style.bold = textStyle.bold;
      style.italic = textStyle.italic;
      return style;
    }

    // 折り返した所では描かず、幅も取らない空白
    bool isSpace(char32_t letter)
    {
      return letter == U' ' || letter == U'　';
    }

    // 日本語などの、空白がなくても文字と文字の間で折り返せる文字
    // かな、漢字、全角の記号と英数字、半角のカタカナが入る
    bool breaksBetweenLetters(char32_t letter)
    {
      return (letter >= 0x2E80 && letter <= 0x9FFF)
        || (letter >= 0xF900 && letter <= 0xFAFF)
        || (letter >= 0xFE30 && letter <= 0xFE4F)
        || (letter >= 0xFF00 && letter <= 0xFFEF)
        || (letter >= 0x20000 && letter <= 0x3FFFF);
    }

    // 行の先頭に置かず、はみ出しても前の行に残す文字
    bool staysOnPreviousLine(char32_t letter)
    {
      constexpr std::u32string_view letters = U"、。，．）」』】〕〉》］｝！？：；…‥ー・ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ,.!?)]}:;";
      return letters.find(letter) != std::u32string_view::npos;
    }

    struct LetterWidth
    {
      // 前の文字と同じ行に並んだときのカーニングで、行の先頭では足さない
      int kerning = 0;

      int advance = 0;
    };

    struct LineBreaks
    {
      // lettersと同じ並び
      // 改行(\n)は、その改行で終わる行に入れる
      std::vector<std::size_t> lineOf;

      // lettersと同じ並びで、trueなら折り返した所の空白で、描かず幅も取らない
      std::vector<bool> hidden;

      std::size_t count = 1;
    };

    // 改行(\n)と、wrapWidthに値があればその幅での折り返しで、行を分ける
    // 前から順に、収まる所まで今の行に詰めていく
    LineBreaks breakLines(const std::u32string& letters, const std::vector<LetterWidth>& widths, std::optional<int> wrapWidth)
    {
      const std::size_t count = letters.size();
      LineBreaks breaks;
      breaks.lineOf.assign(count, 0);
      breaks.hidden.assign(count, false);

      std::size_t line = 0;
      std::size_t lineBegin = 0;
      int lineWidth = 0;

      // 空白しかない行では、何も見えない行を作らないよう折り返さない
      bool lineHasLetter = false;

      const auto widthOf = [&](std::size_t index)
      {
        return (index == lineBegin ? 0 : widths[index].kerning) + widths[index].advance;
      };

      const auto measure = [&](std::size_t from, std::size_t to)
      {
        int width = 0;
        for (std::size_t index = from; index < to; ++index)
        {
          width += widthOf(index);
        }
        return width;
      };

      // 前の行の終わりの空白は隠す
      const auto startLine = [&](std::size_t index)
      {
        for (std::size_t back = index; back > lineBegin && isSpace(letters[back - 1]); --back)
        {
          breaks.hidden[back - 1] = true;
        }
        ++line;
        lineBegin = index;
        lineWidth = 0;
        lineHasLetter = false;
      };

      const auto place = [&](std::size_t index)
      {
        breaks.lineOf[index] = line;
        lineWidth += widthOf(index);
        lineHasLetter = lineHasLetter || !isSpace(letters[index]);
      };

      // 英語などは空白の後で、日本語などは文字と文字の間で折り返す
      const auto canBreakBefore = [&](std::size_t index)
      {
        const char32_t letter = letters[index];
        if (isSpace(letter) || staysOnPreviousLine(letter))
        {
          return false;
        }
        const char32_t previous = letters[index - 1];
        return isSpace(previous) || breaksBetweenLetters(previous) || breaksBetweenLetters(letter);
      };

      std::size_t index = 0;
      while (index < count)
      {
        if (letters[index] == U'\n')
        {
          breaks.lineOf[index] = line;
          ++line;
          lineBegin = index + 1;
          lineWidth = 0;
          lineHasLetter = false;
          ++index;
          continue;
        }
        if (!wrapWidth)
        {
          place(index);
          ++index;
          continue;
        }

        // 次に折り返せる所までのかたまり(英語の1語など)の途中では折り返さない
        std::size_t end = index + 1;
        while (end < count && letters[end] != U'\n' && !canBreakBefore(end))
        {
          ++end;
        }

        // 収まるかは、終わりの空白と行の先頭に置かない文字を除いて測る
        // 除いた文字は、はみ出しても前の行に残す
        std::size_t fitEnd = end;
        while (fitEnd > index && (isSpace(letters[fitEnd - 1]) || staysOnPreviousLine(letters[fitEnd - 1])))
        {
          --fitEnd;
        }

        if (lineHasLetter && lineWidth + measure(index, fitEnd) > *wrapWidth)
        {
          startLine(index);
        }
        if (lineWidth + measure(index, fitEnd) <= *wrapWidth)
        {
          for (; index < end; ++index)
          {
            place(index);
          }
          continue;
        }

        // 1行に収まらない語は、はみ出す文字の前で折り返す
        // 行の先頭に置かない文字の前と、まだ文字のない行では折り返さない
        for (; index < end; ++index)
        {
          const char32_t letter = letters[index];
          if (lineHasLetter && !isSpace(letter) && !staysOnPreviousLine(letter) && lineWidth + widthOf(index) > *wrapWidth)
          {
            startLine(index);
          }
          place(index);
        }
      }
      breaks.count = line + 1;
      return breaks;
    }

    // 行の高さを決める大きさを行ごとに返す
    // 文字のない行は、その行を終える改行の大きさを使う
    // lettersは空でないこと
    std::vector<double> lineSizes(const TextScript& script, const LineBreaks& breaks)
    {
      // 負の値はまだ文字がないことを表す
      std::vector<double> sizes(breaks.count, -1.0);
      for (std::size_t index = 0; index < script.letters.size(); ++index)
      {
        // 隠した空白は、行の高さにも関わらない
        if (breaks.hidden[index])
        {
          continue;
        }
        const std::size_t line = breaks.lineOf[index];
        const double size = script.styles[index].size;
        if (script.letters[index] == U'\n')
        {
          if (sizes[line] < 0.0)
          {
            sizes[line] = size;
          }
          continue;
        }
        sizes[line] = std::max(sizes[line], size);
      }
      // 改行で終わる文の最後の空の行は、最後の改行の大きさを使う
      if (sizes.back() < 0.0)
      {
        sizes.back() = script.styles.back().size;
      }
      return sizes;
    }

    // まだ出していない文字も含めて並べる
    // wrapWidthに値があれば、その幅で折り返す
    // 縁取りは送り幅と行の高さを変えないので、縁の有無で文字の位置はずれない
    // 大きさの違う文字は下の基準線でそろえ、行の高さはその行でいちばん大きい文字に合わせる
    TextLayout layOut(FontState& font, const TextScript& script, const FontLook& look, std::optional<int> wrapWidth)
    {
      TextLayout layout;
      if (script.letters.empty())
      {
        return layout;
      }
      const std::size_t count = script.letters.size();
      layout.letters.resize(count);

      MetricsCache cache(*font.file);

      // 折り返す所を決めるため、並べる前に全ての文字の幅を測る
      // glyphsの-1は、改行と大きさが0の文字で、描かず幅も取らない
      std::vector<LetterWidth> widths(count);
      std::vector<int> glyphs(count, -1);
      int previousGlyph = -1;
      double previousSize = 0.0;
      for (std::size_t index = 0; index < count; ++index)
      {
        const char32_t codepoint = script.letters[index];
        const TextStyle& textStyle = script.styles[index];
        const double size = textStyle.size;
        if (codepoint == U'\n' || !(size > 0.0))
        {
          previousGlyph = -1;
          continue;
        }
        const int glyph = font.file->glyphIndex(codepoint);
        glyphs[index] = glyph;

        // 大きさの違う文字の間は詰めない
        if (previousGlyph >= 0 && previousSize == size)
        {
          widths[index].kerning = font.file->kerning(previousGlyph, glyph, size);
        }
        widths[index].advance = findGlyph(font, glyph, size, glyphStyleOf(look, textStyle)).advance;
        previousGlyph = glyph;
        previousSize = size;
      }
      const LineBreaks breaks = breakLines(script.letters, widths, wrapWidth);

      // 行ごとの基準線を先に決める
      const std::vector<double> sizes = lineSizes(script, breaks);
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
      std::vector<int> lineWidths(breaks.count, 0);

      int penX = 0;
      for (std::size_t index = 0; index < count; ++index)
      {
        const std::size_t line = breaks.lineOf[index];
        const bool lineStart = index == 0 || line != breaks.lineOf[index - 1];
        if (lineStart)
        {
          penX = 0;
        }
        const TextStyle& textStyle = script.styles[index];
        LetterPlace& place = layout.letters[index];
        place.x = penX;
        place.y = baselines[line];
        place.color = textStyle.color;
        place.outlineColor = textStyle.outlineColor;

        // 改行、大きさが0の文字、折り返した所の空白は描かず、幅も取らない
        const int glyph = glyphs[index];
        if (glyph < 0 || breaks.hidden[index])
        {
          continue;
        }
        const double size = textStyle.size;
        if (!lineStart)
        {
          penX += widths[index].kerning;
          place.x = penX;
        }
        place.size = size;
        const LineMetrics metrics = cache.get(size);

        // この文字の大きさで見た行の上端を、基準線から測る
        const int lineTop = -metrics.ascent;

        // findGlyphの戻り値は、後で別の文字を探してもunordered_mapの仕様で無効にならない
        const GlyphStyle style = glyphStyleOf(look, textStyle);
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
        lineWidths[line] = penX;
      }

      const int width = *std::max_element(lineWidths.begin(), lineWidths.end());
      layout.width = width;

      // 各行を寄せ方の横の向きにそろえる
      // 中央にそろえて半端が出るときは左へ寄せ、文字を整数のピクセルに置く
      const double ratioX = anchorRatio(look.anchor).x;
      for (std::size_t index = 0; index < count; ++index)
      {
        const int lineWidth = lineWidths[breaks.lineOf[index]];
        layout.letters[index].x += std::floor((width - lineWidth) * ratioX);
      }
      return layout;
    }

    // 並べ方を探し、なければ文字列を読んで作る
    TextLayoutEntry& entryFor(const TextState& text, const FontLook& look, const std::vector<std::string>& values)
    {
      for (const std::unique_ptr<TextLayoutEntry>& entry : text.layouts)
      {
        if (entry->look == look && entry->values == values)
        {
          return *entry;
        }
      }
      auto entry = std::make_unique<TextLayoutEntry>();
      entry->look = look;
      entry->values = values;
      entry->script = parseTextMarkup(text.markup, baseStyleOf(look), values);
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

  const TextScript& scriptFor(const TextState& text, const FontLook& look, const std::vector<std::string>& values)
  {
    return entryFor(text, look, values).script;
  }

  const TextLayout* layoutFor(const TextState& text, FontState& font, const FontLook& look, const std::vector<std::string>& values, std::optional<int> wrapWidth)
  {
    if (font.file == nullptr)
    {
      return nullptr;
    }
    TextLayoutEntry& entry = entryFor(text, look, values);

    auto found = entry.layouts.find(wrapWidth);
    if (found == entry.layouts.end())
    {
      found = entry.layouts.emplace(wrapWidth, layOut(font, entry.script, look, wrapWidth)).first;
    }
    return &found->second;
  }

  std::optional<int> wrapWidthOf(const DrawnTextState& drawn, const FontState& font)
  {
    if (!font.wrap)
    {
      return std::nullopt;
    }
    const std::shared_ptr<LayerState> layer = font.layerState.lock();
    if (layer == nullptr || layer->window == nullptr)
    {
      return std::nullopt;
    }

    const double half = wrapScreenWidth(*layer->window) / 2.0;

    // .smooth()で動かしている間に折り返す所が変わらないよう、行き先の位置で測る
    const double x = drawn.xTransition.destination();
    const double toRight = half - x;
    const double toLeft = x + half;

    double width = 0.0;
    switch (font.anchor)
    {
      case Anchor::topLeft:
      case Anchor::left:
      case Anchor::bottomLeft:
        width = toRight;
        break;
      case Anchor::topRight:
      case Anchor::right:
      case Anchor::bottomRight:
        width = toLeft;
        break;
      case Anchor::top:
      case Anchor::center:
      case Anchor::bottom:
      default:
        width = 2.0 * std::min(toRight, toLeft);
        break;
    }

    constexpr auto widest = static_cast<double>(std::numeric_limits<int>::max());
    return static_cast<int>(std::clamp(std::floor(width), 0.0, widest));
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
    const std::optional<int> nowWrapWidth = wrapWidthOf(drawn, *font);
    const TextLayout* now = layoutFor(text, *font, nowLook, drawn.values, nowWrapWidth);

    TextLook look;
    look.x = drawn.x;
    look.y = drawn.y;
    look.width = now->width;
    look.height = now->height;
    look.anchor = nowLook.anchor;
    look.now = now;
    look.script = &scriptFor(text, nowLook, drawn.values);
    look.alpha = alpha;

    // その周期にdraw()したものは、前の値がないので今の値で描く
    if (!drawn.hasPrevious)
    {
      return look;
    }
    look.x = interpolate(drawn.previousX, drawn.x, alpha);
    look.y = interpolate(drawn.previousY, drawn.y, alpha);

    // 寄せ方と折り返す幅と{}の値は途中の値に意味がないので、変わったときは今の並べ方のまま描く
    if (!font->hasPrevious || font->previous == nowLook || font->previous.anchor != nowLook.anchor || drawn.previousWrapWidth != nowWrapWidth || drawn.previousValueChanges != drawn.valueChanges)
    {
      return look;
    }
    const TextLayout* previous = layoutFor(text, *font, font->previous, drawn.values, drawn.previousWrapWidth);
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

    // 文字送りを終えたものは、{}の値を変えて文字が増えても全て描く
    const auto hidden = [&drawn](const PlacedGlyph& glyph)
    {
      return !drawn.finished && glyph.letter >= drawn.revealed;
    };

    const auto addAll = [&](const std::vector<PlacedGlyph>& glyphs, bool ring)
    {
      int layers = 0;
      for (const PlacedGlyph& glyph : glyphs)
      {
        if (hidden(glyph))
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
          if (hidden(glyph))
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
