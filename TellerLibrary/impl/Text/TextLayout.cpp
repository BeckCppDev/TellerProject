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

// 文字の配置と描画用の画像一覧の作成
namespace Teller::Internal {
namespace {
// 大きさごとの行の寸法のキャッシュ
class MetricsCache {
public:
  explicit MetricsCache(const FontFile &file) : file_(file) {}

  [[nodiscard]] LineMetrics get(double size) {
    for (const auto &[cachedSize, metrics] : entries_) {
      if (cachedSize == size) {
        return metrics;
      }
    }
    entries_.emplace_back(size, file_.lineMetrics(size));
    return entries_.back().second;
  }

private:
  const FontFile &file_;
  std::vector<std::pair<double, LineMetrics>> entries_;
};

// タグなしの見た目
TextStyle baseStyleOf(const FontLook &look) {
  TextStyle style;
  style.bold = look.bold;
  style.italic = look.italic;
  style.underline = look.underline;
  style.strikethrough = look.strikethrough;
  style.outline = look.outline;
  style.outlineColor = {look.outlineColor, false};
  style.size = look.size;
  return style;
}

GlyphStyle glyphStyleOf(const FontLook &look, const TextStyle &textStyle) {
  GlyphStyle style;
  style.antialias = look.antialias;
  style.bold = textStyle.bold;
  style.italic = textStyle.italic;
  return style;
}

// 折り返し位置では非表示
bool isSpace(char32_t letter) { return letter == U' ' || letter == U'　'; }

// 文字間で折り返し可能な文字
bool breaksBetweenLetters(char32_t letter) {
  return (letter >= 0x2E80 && letter <= 0x9FFF) ||
         (letter >= 0xF900 && letter <= 0xFAFF) ||
         (letter >= 0xFE30 && letter <= 0xFE4F) ||
         (letter >= 0xFF00 && letter <= 0xFFEF) ||
         (letter >= 0x20000 && letter <= 0x3FFFF);
}

// 行頭禁止文字
bool staysOnPreviousLine(char32_t letter) {
  constexpr std::u32string_view letters =
      U"、。，．）」』】〕〉》］｝！？：；…‥ー・ぁぃぅぇぉっゃゅょゎァィゥェォ"
      U"ッャュョヮヵヶ,.!?)]}:;";
  return letters.find(letter) != std::u32string_view::npos;
}

// 本家の日本語版と同じ横幅
int gridWidthOf(char32_t letter, bool japanese) {
  if (!japanese) {
    return 16;
  }
  if (letter == U' ' || letter >= 0xFF61) {
    return 14;
  }
  if (letter < 0x0400 || letter == 0x2013) {
    return 16;
  }
  return 26;
}

// 本家の日本語版と同じフォント
constexpr std::string_view originalFontFamily = "JF Dot Shinonome Gothic 14";

// 本家と同じ描画位置のずれ(右が正)
int gridShiftOf(const std::u32string &letters, std::size_t index,
                bool isOriginalFont) {
  // 本家のフォントデータ固有のずれ
  constexpr std::u32string_view shifted =
      U"うぉかアスチドｭｮｯｰｱｲｶｷｸｹｺｼｽｾﾀﾁﾂﾃﾄﾅﾆﾈﾉﾊﾌﾍﾏﾐﾑﾒﾓﾔﾕﾖﾗﾙﾚﾛﾜﾝﾞﾟ";
  const char32_t letter = letters[index];
  int shift = 0;
  if (isOriginalFont && shifted.find(letter) != std::u32string_view::npos) {
    shift += 2;
  }

  // 全角文字の直後の半角文字
  if (index > 0 && (letter < 0x0400 || letter == 0x2013)) {
    const char32_t previous = letters[index - 1];
    if (previous >= 0x0400 && previous < 0xFF01 && previous != 0x2013 &&
        previous != 0x3000) {
      shift += 2;
    }
  }
  return shift;
}

// 折り返せる文字が1つでもあれば日本語
bool isJapanese(const std::u32string &letters) {
  return std::ranges::any_of(letters, breaksBetweenLetters);
}

// 空の段落は対象外
void addAsterisks(TextScript &script, const TextStyle &baseStyle) {
  const char32_t mark = isJapanese(script.letters) ? U'\uFF0A' : U'*';

  std::u32string letters;
  std::vector<TextDelay> delays;
  std::vector<TextStyle> styles;
  const auto add = [&](char32_t letter, const TextDelay &delay,
                       const TextStyle &style) {
    letters.push_back(letter);
    delays.push_back(delay);
    styles.push_back(style);
  };

  bool paragraphStart = true;
  for (std::size_t index = 0; index < script.letters.size(); ++index) {
    const char32_t letter = script.letters[index];
    TextDelay delay = script.delays[index];
    if (paragraphStart && letter != U'\n') {
      TextDelay following;
      following.pace = TextPace::font;
      if (delay.inSpeedTag) {
        following.inSpeedTag = true;
        following.pace = TextPace::tagged;
        following.lettersPerSecond = delay.lettersPerSecond;
      }
      add(mark, delay, baseStyle); // 最初の文字の待ちを継承
      add(U' ', following, baseStyle);
      delay = following;
    }
    add(letter, delay, script.styles[index]);
    paragraphStart = letter == U'\n';
  }
  script.letters = std::move(letters);
  script.delays = std::move(delays);
  script.styles = std::move(styles);
}

struct LetterWidth {
  int kerning = 0; // 行頭では0
  int advance = 0;
};

struct LineBreaks {
  std::vector<std::size_t> lineOf; // 文字ごとの行番号(改行は前の行)
  std::vector<bool> hidden;        // 折り返し位置の空白
  std::size_t count = 1;
};

// 改行とwrapWidthによる行分割
// indentsは折り返し後の行頭の幅(空なら全て0)
// inBoxなら行頭禁止文字の超過は1文字まで
LineBreaks breakLines(const std::u32string &letters,
                      const std::vector<LetterWidth> &widths,
                      std::optional<int> wrapWidth,
                      const std::vector<int> &indents, bool inBox) {
  const std::size_t count = letters.size();
  LineBreaks breaks;
  breaks.lineOf.assign(count, 0);
  breaks.hidden.assign(count, false);

  std::size_t line = 0;
  std::size_t lineBegin = 0;
  std::size_t paragraphBegin = 0;
  int lineWidth = 0;

  bool lineHasLetter = false; // 空白のみの行は折り返しなし

  const auto widthOf = [&](std::size_t index) {
    return (index == lineBegin ? 0 : widths[index].kerning) +
           widths[index].advance;
  };

  const auto measure = [&](std::size_t from, std::size_t to) {
    int width = 0;
    for (std::size_t index = from; index < to; ++index) {
      width += widthOf(index);
    }
    return width;
  };

  const auto startLine = [&](std::size_t index) {
    for (std::size_t back = index;
         back > lineBegin && isSpace(letters[back - 1]); --back) {
      breaks.hidden[back - 1] = true; // 行末の空白
    }
    ++line;
    lineBegin = index;
    lineWidth = indents.empty() ? 0 : indents[index];
    lineHasLetter = false;
  };

  const auto place = [&](std::size_t index) {
    breaks.lineOf[index] = line;
    lineWidth += widthOf(index);
    lineHasLetter = lineHasLetter || !isSpace(letters[index]);
  };

  // 英語: 空白の後 / 日本語: 文字間
  const auto canBreakBefore = [&](std::size_t index) {
    const char32_t letter = letters[index];
    if (isSpace(letter) || staysOnPreviousLine(letter)) {
      return false;
    }
    // ＊だけの行の防止
    if (!indents.empty() && index == paragraphBegin + 2) {
      return false;
    }
    const char32_t previous = letters[index - 1];
    return isSpace(previous) || breaksBetweenLetters(previous) ||
           breaksBetweenLetters(letter);
  };

  std::size_t index = 0;
  while (index < count) {
    if (letters[index] == U'\n') {
      breaks.lineOf[index] = line;
      ++line;
      lineBegin = index + 1;
      paragraphBegin = index + 1;
      lineWidth = 0;
      lineHasLetter = false;
      ++index;
      continue;
    }
    if (!wrapWidth) {
      place(index);
      ++index;
      continue;
    }

    // 分割できない範囲
    std::size_t end = index + 1;
    while (end < count && letters[end] != U'\n' && !canBreakBefore(end)) {
      ++end;
    }

    // 行末の空白と行頭禁止文字は超過可
    std::size_t fitEnd = end;
    bool canHang = true;
    while (fitEnd > index &&
           (isSpace(letters[fitEnd - 1]) ||
            (canHang && staysOnPreviousLine(letters[fitEnd - 1])))) {
      canHang = !inBox || isSpace(letters[fitEnd - 1]);
      --fitEnd;
    }

    if (lineHasLetter && lineWidth + measure(index, fitEnd) > *wrapWidth) {
      startLine(index);
    }
    if (lineWidth + measure(index, fitEnd) <= *wrapWidth) {
      for (; index < end; ++index) {
        place(index);
      }
      continue;
    }

    // 1行を超える単語は途中で分割
    for (; index < end; ++index) {
      const char32_t letter = letters[index];
      const bool hangs =
          staysOnPreviousLine(letter) && (!inBox || lineWidth <= *wrapWidth);
      if (lineHasLetter && !isSpace(letter) && !hangs &&
          lineWidth + widthOf(index) > *wrapWidth) {
        startLine(index);
      }
      place(index);
    }
  }
  breaks.count = line + 1;
  return breaks;
}

// 行ごとの最大の文字サイズ(lettersは1文字以上)
std::vector<double> lineSizes(const TextScript &script,
                              const LineBreaks &breaks) {
  std::vector<double> sizes(breaks.count, -1.0); // 負は文字なし
  for (std::size_t index = 0; index < script.letters.size(); ++index) {
    if (breaks.hidden[index]) {
      continue;
    }
    const std::size_t line = breaks.lineOf[index];
    const double size = script.styles[index].size;
    if (script.letters[index] == U'\n') {
      if (sizes[line] < 0.0) {
        sizes[line] = size; // 改行の文字サイズ
      }
      continue;
    }
    sizes[line] = std::max(sizes[line], size);
  }
  if (sizes.back() < 0.0) { // 末尾の改行後の行
    sizes.back() = script.styles.back().size;
  }
  return sizes;
}

// 未表示の文字を含む
// 異なるサイズは基準線で整列
TextLayout layOut(FontState &font, const TextScript &script,
                  const FontLook &look, std::optional<int> wrapWidth) {
  TextLayout layout;
  if (script.letters.empty()) {
    return layout;
  }
  const std::size_t count = script.letters.size();
  layout.letters.resize(count);

  MetricsCache cache(*font.file);

  const std::optional<TextGrid> &grid = look.grid;
  const bool japanese = grid.has_value() && isJapanese(script.letters);
  const bool isOriginalFont =
      japanese && font.file->isFamily(originalFontFamily);

  // 折り返し用の幅の測定
  std::vector<LetterWidth> widths(count);
  std::vector<int> glyphs(count, -1); // -1は改行かサイズ0
  int previousGlyph = -1;
  double previousSize = 0.0;
  for (std::size_t index = 0; index < count; ++index) {
    const char32_t codepoint = script.letters[index];
    const TextStyle &textStyle = script.styles[index];
    const double size = textStyle.size;
    if (codepoint == U'\n' || !(size > 0.0)) {
      previousGlyph = -1;
      continue;
    }
    const int glyph = font.file->glyphIndex(codepoint);
    glyphs[index] = glyph;

    if (grid) {
      widths[index].advance = gridWidthOf(codepoint, japanese);
    } else {
      // 異なるサイズ間はカーニングなし
      if (previousGlyph >= 0 && previousSize == size) {
        widths[index].kerning = font.file->kerning(previousGlyph, glyph, size);
      }
      widths[index].advance =
          findGlyph(font, glyph, size, glyphStyleOf(look, textStyle)).advance;
    }
    previousGlyph = glyph;
    previousSize = size;
  }

  // 折り返し後の字下げ(＊と空白の幅)
  std::vector<int> indents;
  if (grid && grid->asterisk) {
    indents.assign(count, 0);
    std::size_t begin = 0;
    while (begin < count) {
      std::size_t end = begin;
      while (end < count && script.letters[end] != U'\n') {
        ++end;
      }
      if (end > begin + 1) {
        std::fill(indents.begin() + static_cast<std::ptrdiff_t>(begin),
                  indents.begin() + static_cast<std::ptrdiff_t>(end),
                  widths[begin].advance + widths[begin + 1].advance);
      }
      begin = end + 1;
    }
  }
  const LineBreaks breaks =
      breakLines(script.letters, widths, wrapWidth, indents, grid.has_value());

  const std::vector<double> sizes = lineSizes(script, breaks);
  std::vector<int> baselines;
  int nextTop = 0;
  int lastTop = 0;
  for (const double size : sizes) {
    const LineMetrics lineMetrics = cache.get(size);
    lastTop = nextTop;
    baselines.push_back(nextTop + lineMetrics.ascent);
    nextTop += grid ? (japanese ? 38 : 36) : lineMetrics.lineSkip;
  }
  layout.height = lastTop + cache.get(sizes.back()).height;

  std::vector<int> lineWidths(breaks.count, 0);

  int penX = 0;
  for (std::size_t index = 0; index < count; ++index) {
    const std::size_t line = breaks.lineOf[index];
    const bool lineStart = index == 0 || line != breaks.lineOf[index - 1];
    if (lineStart) {
      const bool paragraphStart =
          index == 0 || script.letters[index - 1] == U'\n';
      penX = paragraphStart || indents.empty() ? 0 : indents[index];
    }
    const TextStyle &textStyle = script.styles[index];
    LetterPlace &place = layout.letters[index];
    place.x = penX;
    place.y = baselines[line];
    place.color = textStyle.color;
    place.outlineColor = textStyle.outlineColor;

    const int glyph = glyphs[index];
    if (glyph < 0 || breaks.hidden[index]) {
      continue;
    }
    const double size = textStyle.size;
    if (!lineStart) {
      penX += widths[index].kerning;
      place.x = penX;
    }
    place.size = size;
    const LineMetrics metrics = cache.get(size);

    const int lineTop = -metrics.ascent; // 基準線が原点

    const GlyphStyle style = glyphStyleOf(look, textStyle);
    // 追加後も参照は有効
    const CachedGlyph &cached = findGlyph(font, glyph, size, style);
    const int shift =
        japanese ? gridShiftOf(script.letters, index, isOriginalFont) : 0;
    if (cached.image != nullptr) {
      layout.fills.push_back({cached.image,
                              static_cast<double>(cached.left + shift),
                              static_cast<double>(cached.top), index});
    }
    if (textStyle.outline > 0) {
      GlyphStyle ringStyle = style;
      ringStyle.outline = textStyle.outline;
      const CachedGlyph &ring = findGlyph(font, glyph, size, ringStyle);
      if (ring.image != nullptr) {
        layout.rings.push_back({ring.image,
                                static_cast<double>(ring.left + shift),
                                static_cast<double>(ring.top), index});
      }
    }

    // 空白も対象
    const int advance = widths[index].advance;
    if ((textStyle.underline || textStyle.strikethrough) && advance > 0) {
      const LineMetrics ringMetrics =
          textStyle.outline > 0
              ? font.file->lineMetrics(size, textStyle.outline)
              : metrics;
      const auto addLine = [&](int fillTop, int ringTop) {
        layout.fills.push_back(
            {findLineImage(font, advance, metrics.lineThickness), 0.0,
             static_cast<double>(lineTop + fillTop), index});
        if (textStyle.outline > 0) {
          const int ringWidth = advance + 2 * textStyle.outline;
          layout.rings.push_back(
              {findLineImage(font, ringWidth, ringMetrics.lineThickness),
               static_cast<double>(-textStyle.outline),
               static_cast<double>(lineTop + ringTop), index});
        }
      };
      if (textStyle.underline) {
        addLine(metrics.underlineTop, ringMetrics.underlineTop);
      }
      if (textStyle.strikethrough) {
        addLine(metrics.strikethroughTop, ringMetrics.strikethroughTop);
      }
    }

    penX += advance;
    lineWidths[line] = penX;
  }

  const int width = *std::max_element(lineWidths.begin(), lineWidths.end());
  layout.width = width;

  const double ratioX = anchorRatio(look.anchor).x;
  for (std::size_t index = 0; index < count; ++index) {
    const int lineWidth = lineWidths[breaks.lineOf[index]];
    // 整数位置への切り捨て
    layout.letters[index].x += std::floor((width - lineWidth) * ratioX);
  }
  return layout;
}

TextLayoutEntry &entryFor(const TextState &text, const FontLook &look,
                          const std::vector<std::string> &values) {
  for (const std::unique_ptr<TextLayoutEntry> &entry : text.layouts) {
    if (entry->look == look && entry->values == values) {
      return *entry;
    }
  }
  auto entry = std::make_unique<TextLayoutEntry>();
  entry->look = look;
  entry->values = values;
  entry->script = parseTextMarkup(text.markup, baseStyleOf(look), values);
  if (look.grid && look.grid->asterisk) {
    addAsterisks(entry->script, baseStyleOf(look));
  }
  text.layouts.push_back(std::move(entry));
  return *text.layouts.back();
}

double snapToPixel(double value) { return std::floor(value + 0.5); }

// 下が正
struct Offset {
  double x = 0.0;
  double y = 0.0;
};

// 全ての文で共通
double effectTick(double alpha) {
  const double tick = static_cast<double>(clockFrames()) - (1.0 - alpha);
  return std::max(tick, 0.0);
}

// 0度は右・90度は上(本家と同じ)
void addCircle(const TextCircle &circle, std::size_t letter, double tick,
               Offset &offset) {
  if (!(circle.radius > 0.0)) {
    return;
  }
  // 精度の維持
  const double degrees = std::fmod(
      circle.turn * tick + circle.letterStep * static_cast<double>(letter),
      360.0);
  const double radians = degrees * std::numbers::pi / 180.0;
  offset.x += circle.radius * std::cos(radians);
  offset.y -= circle.radius * std::sin(radians);
}

// 残像1枚
struct AfterimageLayer {
  double reach = 0.0; // 乱数(-1〜1)の倍率(px)
  double biasY = 0.0; // 中心の縦のずれ(px・負は上)
  std::uint8_t alpha = 255;
};

// 本家のアズリエル登場時の名前
// 24px・7枚で本家と同じ
AfterimageLayer afterimageLayer(const TextAfterimage &look, int layer) {
  AfterimageLayer result;

  int permille = 0; // 濃さ(千分率)
  if (layer < 2) {  // 内側の2枚
    result.reach = look.spread / 12.0;
    permille = layer == 0 ? 900 : 700;

    if (layer == 1) {
      result.biasY = -look.spread / 24.0; // 2枚目のみ上(本家と同じ)
    }
  } else {
    // 最も外側がspread
    result.reach = look.spread * layer / (look.layers - 1);
    // 500から100へ等間隔
    permille =
        look.layers <= 3 ? 500 : 500 - 400 * (layer - 2) / (look.layers - 3);
  }
  result.alpha = static_cast<std::uint8_t>((permille * 255 + 500) / 1000);
  return result;
}

constexpr double rainbowSeconds = 2.0;

// 赤 -> 黄 -> 緑 -> 水色 -> 青 -> 紫
std::uint32_t rainbowColor(double tick) {
  const int fps = clockFps();
  const double period = rainbowSeconds * static_cast<double>(fps > 0 ? fps : 1);

  // 6区間×255段階
  const double position = std::fmod(tick, period) / period * 6.0 * 255.0;
  const int section = std::clamp(static_cast<int>(position / 255.0), 0, 5);
  const auto rising = static_cast<std::uint32_t>(
      std::clamp(std::lround(position - section * 255.0), 0L, 255L));
  const std::uint32_t falling = 255 - rising;

  std::uint32_t r = 0;
  std::uint32_t g = 0;
  std::uint32_t b = 0;
  switch (section) {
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

// 補間後の文字1つ
struct LetterAt {
  double x;
  double y;
  double scale; // 現在の大きさに対する割合
  std::uint32_t outlineRgb;
};
} // namespace

const TextScript &scriptFor(const TextState &text, const FontLook &look,
                            const std::vector<std::string> &values) {
  return entryFor(text, look, values).script;
}

const TextLayout *layoutFor(const TextState &text, FontState &font,
                            const FontLook &look,
                            const std::vector<std::string> &values,
                            std::optional<int> wrapWidth) {
  if (font.file == nullptr) {
    return nullptr;
  }
  TextLayoutEntry &entry = entryFor(text, look, values);

  auto found = entry.layouts.find(wrapWidth);
  if (found == entry.layouts.end()) {
    found = entry.layouts
                .emplace(wrapWidth, layOut(font, entry.script, look, wrapWidth))
                .first;
  }
  return &found->second;
}

std::optional<int> wrapWidthOf(const DrawnTextState &drawn,
                               const FontState &font) {
  if (font.grid) {
    return std::max(font.grid->wrapWidth, 0);
  }
  if (!font.wrap) {
    return std::nullopt;
  }
  const std::shared_ptr<LayerState> layer = font.layerState.lock();
  if (layer == nullptr || layer->window == nullptr) {
    return std::nullopt;
  }

  const double half = wrapScreenWidth(*layer->window) / 2.0;

  // .smooth()中の折り返し位置の固定
  const double x = drawn.xTransition.destination();
  const double toRight = half - x;
  const double toLeft = x + half;

  double width = 0.0;
  switch (font.anchor) {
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

// 設定の変更時は前後の配置を補間
std::optional<TextLook> lookAt(const DrawnTextState &drawn, double alpha) {
  const TextState &text = *drawn.owner;
  const std::shared_ptr<FontState> font = text.fontState.lock();
  if (font == nullptr || font->file == nullptr) {
    return std::nullopt;
  }
  const FontLook nowLook = currentLook(*font);
  const std::optional<int> nowWrapWidth = wrapWidthOf(drawn, *font);
  const TextLayout *now =
      layoutFor(text, *font, nowLook, drawn.values, nowWrapWidth);

  TextLook look;
  look.x = drawn.x;
  look.y = drawn.y;
  look.width = now->width;
  look.height = now->height;
  look.anchor = nowLook.anchor;
  look.now = now;
  look.script = &scriptFor(text, nowLook, drawn.values);
  look.alpha = alpha;

  if (!drawn.hasPrevious) { // draw()した周期
    return look;
  }
  look.x = interpolate(drawn.previousX, drawn.x, alpha);
  look.y = interpolate(drawn.previousY, drawn.y, alpha);

  // 基準点・折り返し幅・{}の変更時は補間なし
  if (!font->hasPrevious || font->previous == nowLook ||
      font->previous.anchor != nowLook.anchor ||
      drawn.previousWrapWidth != nowWrapWidth ||
      drawn.previousValueChanges != drawn.valueChanges) {
    return look;
  }
  const TextLayout *previous = layoutFor(text, *font, font->previous,
                                         drawn.values, drawn.previousWrapWidth);
  if (previous->letters.size() != now->letters.size()) {
    return look;
  }
  look.previous = previous;
  look.width = interpolate(previous->width, now->width, alpha);
  look.height = interpolate(previous->height, now->height, alpha);
  return look;
}

std::vector<GlyphQuad> glyphQuads(const TextToRender &text, double centerX,
                                  double centerY) {
  const DrawnTextState &drawn = *text.drawn;
  const TextLook &look = text.look;
  const TextLayout &now = *look.now;
  const TextScript &script = *look.script;

  const AnchorRatio ratio = anchorRatio(look.anchor);
  const double boxLeft = centerX + look.x - ratio.x * look.width;
  const double boxTop = centerY - look.y - ratio.y * look.height; // 下が正

  const double tick = effectTick(look.alpha);
  const std::uint32_t rainbow = rainbowColor(tick);

  std::vector<LetterAt> letters(now.letters.size());
  for (std::size_t index = 0; index < now.letters.size(); ++index) {
    const LetterPlace &place = now.letters[index];
    LetterAt &at = letters[index];
    at = {place.x, place.y, 1.0, place.outlineColor.rgb};
    if (look.previous == nullptr) {
      continue;
    }
    const LetterPlace &previous = look.previous->letters[index];
    at.x = interpolate(previous.x, place.x, look.alpha);
    at.y = interpolate(previous.y, place.y, look.alpha);
    if (place.size > 0.0) {
      at.scale =
          interpolate(previous.size, place.size, look.alpha) / place.size;
    }
    at.outlineRgb = static_cast<std::uint32_t>(
        mixRgb(previous.outlineColor.rgb, place.outlineColor.rgb, look.alpha));
  }

  // 縁取りと線も対象
  const auto motion = [&](std::size_t letter) {
    Offset offset;
    const TextStyle &style = script.styles[letter];
    if (style.shake > 0.0 && letter * 2 + 1 < drawn.shakeOffsets.size()) {
      offset.x += drawn.shakeOffsets[letter * 2];
      offset.y += drawn.shakeOffsets[letter * 2 + 1];
    }
    addCircle(style.circle, letter, tick, offset);
    addCircle(style.bubble, letter, tick, offset);
    return offset;
  };

  std::vector<GlyphQuad> quads;

  const auto addQuad = [&](const PlacedGlyph &glyph, bool ring,
                           const Offset &offset, std::uint8_t alpha) {
    const LetterAt &at = letters[glyph.letter];
    const LetterPlace &place = now.letters[glyph.letter];
    const TextColor &color = ring ? place.outlineColor : place.color;
    std::uint32_t rgb = ring ? at.outlineRgb : color.rgb;
    if (color.rainbow) {
      rgb = rainbow;
    }
    quads.push_back({
        .image = glyph.image.get(),
        .left = static_cast<float>(
            snapToPixel(boxLeft + at.x + glyph.offsetX * at.scale) +
            snapToPixel(offset.x)),
        .top = static_cast<float>(
            snapToPixel(boxTop + at.y + glyph.offsetY * at.scale) +
            snapToPixel(offset.y)),
        .width =
            static_cast<float>(snapToPixel(glyph.image->surface->w * at.scale)),
        .height =
            static_cast<float>(snapToPixel(glyph.image->surface->h * at.scale)),
        .rgb = rgb,
        .alpha = alpha,
    });
  };

  // 完了後に{}で増えた文字は即時表示
  const auto hidden = [&drawn](const PlacedGlyph &glyph) {
    return !drawn.finished && glyph.letter >= drawn.revealed;
  };

  const auto addAll = [&](const std::vector<PlacedGlyph> &glyphs, bool ring) {
    int layers = 0;
    for (const PlacedGlyph &glyph : glyphs) {
      if (hidden(glyph)) {
        continue;
      }
      // 残像のある文字は後で描画
      const int letterLayers = script.styles[glyph.letter].afterimage.layers;
      if (letterLayers > 0) {
        layers = std::max(layers, letterLayers);
        continue;
      }
      addQuad(glyph, ring, motion(glyph.letter), 255);
    }

    // 本家と同じ重ね順
    for (int layer = 0; layer < layers; ++layer) {
      const auto layerIndex = static_cast<std::size_t>(layer);
      const double randomX = layerIndex * 2 + 1 < drawn.afterimageOffsets.size()
                                 ? drawn.afterimageOffsets[layerIndex * 2]
                                 : 0.0;
      const double randomY = layerIndex * 2 + 1 < drawn.afterimageOffsets.size()
                                 ? drawn.afterimageOffsets[layerIndex * 2 + 1]
                                 : 0.0;
      for (const PlacedGlyph &glyph : glyphs) {
        if (hidden(glyph)) {
          continue;
        }
        const TextAfterimage &afterimage =
            script.styles[glyph.letter].afterimage;
        if (layer >= afterimage.layers) {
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
} // namespace Teller::Internal
