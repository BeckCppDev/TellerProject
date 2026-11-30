#include <Text/TextMarkup.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <system_error>
#include <unordered_set>
#include <vector>

namespace Teller::Internal
{
  namespace
  {
    // 長い待ちを切り詰めて桁あふれを防ぐ
    constexpr std::int64_t maxNanoseconds = 1'000'000'000'000'000'000;
    constexpr std::int64_t maxFrames = 1'000'000'000'000'000'000;
    constexpr std::uint64_t nanosecondsPerSecond = 1'000'000'000;

    std::int64_t addClamped(std::int64_t a, std::int64_t b, std::int64_t limit)
    {
      if (a >= limit - b)
      {
        return limit;
      }
      return a + b;
    }

    // 壊れたバイト列は1バイトずつU+FFFDにする
    char32_t nextCodepoint(std::string_view text, std::size_t& index)
    {
      constexpr char32_t replacement = 0xFFFD;
      const auto byte = [&text](std::size_t at)
      {
        return static_cast<unsigned char>(text[at]);
      };

      const unsigned char first = byte(index);
      int length = 0;
      char32_t codepoint = 0;
      if (first < 0x80)
      {
        ++index;
        return first;
      }
      if ((first & 0xE0) == 0xC0)
      {
        length = 2;
        codepoint = first & 0x1F;
      }
      else if ((first & 0xF0) == 0xE0)
      {
        length = 3;
        codepoint = first & 0x0F;
      }
      else if ((first & 0xF8) == 0xF0)
      {
        length = 4;
        codepoint = first & 0x07;
      }
      else
      {
        ++index;
        return replacement;
      }

      if (index + length > text.size())
      {
        ++index;
        return replacement;
      }
      for (int i = 1; i < length; ++i)
      {
        const unsigned char next = byte(index + i);
        if ((next & 0xC0) != 0x80)
        {
          ++index;
          return replacement;
        }
        codepoint = (codepoint << 6) | (next & 0x3F);
      }

      // 冗長な書き方、サロゲート、範囲外の値を弾く
      constexpr char32_t minimums[] = { 0, 0, 0x80, 0x800, 0x10000 };
      if (codepoint < minimums[length] || (codepoint >= 0xD800 && codepoint <= 0xDFFF) || codepoint > 0x10FFFF)
      {
        ++index;
        return replacement;
      }
      index += length;
      return codepoint;
    }

    // 同じ内容は1度だけ出す
    void warnMarkup(const char* reason, std::string_view tag)
    {
#ifndef NDEBUG
      static std::unordered_set<std::string> warned;
      std::string key(reason);
      key += '\n';
      key += tag;
      if (!warned.insert(key).second)
      {
        return;
      }
      const std::string shown(tag);
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: %s: %s", reason, shown.c_str());
#else
      (void)reason;
      (void)tag;
#endif
    }

    // 1.5_secを1.5とsecに分ける
    // 負の数と無限大は失敗にする
    bool splitValue(std::string_view value, double& number, std::string_view& unit)
    {
      const std::size_t underscore = value.find('_');
      const std::string_view digits = value.substr(0, underscore);
      unit = underscore == std::string_view::npos ? std::string_view() : value.substr(underscore + 1);

      // from_charsはロケールに左右されない
      const char* last = digits.data() + digits.size();
      const auto [end, error] = std::from_chars(digits.data(), last, number);
      if (digits.empty() || error != std::errc() || end != last)
      {
        return false;
      }
      return std::isfinite(number) && number >= 0.0;
    }

    // 色の名前はTeller::Colorの定数と同じ綴り
    struct ColorName
    {
      std::string_view name;
      TextColor color;
    };

    constexpr ColorName colorNames[] = {
      { "black", { 0x000000 } },
      { "white", { 0xFFFFFF } },
      { "red", { 0xFF0000 } },
      { "green", { 0x00FF00 } },
      { "blue", { 0x0000FF } },
      { "yellow", { 0xFFFF00 } },
      { "cyan", { 0x00FFFF } },
      { "magenta", { 0xFF00FF } },
      { "rainbow", { 0xFFFFFF, true } },
    };

    // 色の名前かrainbowでなければnullptr
    const ColorName* findColorName(std::string_view text)
    {
      for (const ColorName& named : colorNames)
      {
        if (text == named.name)
        {
          return &named;
        }
      }
      return nullptr;
    }

    int hexDigit(char c)
    {
      if (c >= '0' && c <= '9')
      {
        return c - '0';
      }
      if (c >= 'A' && c <= 'F')
      {
        return c - 'A' + 10;
      }
      if (c >= 'a' && c <= 'f')
      {
        return c - 'a' + 10;
      }
      return -1;
    }

    // 色の名前かrainbowか#RRGGBB
    bool parseColor(std::string_view text, TextColor& color)
    {
      if (const ColorName* named = findColorName(text))
      {
        color = named->color;
        return true;
      }
      if (text.size() != 7 || text.front() != '#')
      {
        return false;
      }
      std::uint32_t value = 0;
      for (std::size_t i = 1; i < text.size(); ++i)
      {
        const int digit = hexDigit(text[i]);
        if (digit < 0)
        {
          return false;
        }
        value = value * 16 + static_cast<std::uint32_t>(digit);
      }
      color = { value, false };
      return true;
    }

    std::string_view trimSpaces(std::string_view text)
    {
      while (!text.empty() && text.front() == ' ')
      {
        text.remove_prefix(1);
      }
      while (!text.empty() && text.back() == ' ')
      {
        text.remove_suffix(1);
      }
      return text;
    }

    struct TagParts
    {
      std::string_view name;
      std::string_view value;
      bool hasValue = false;
    };

    // =があれば前後で分ける
    TagParts splitTag(std::string_view body)
    {
      const std::size_t equals = body.find('=');
      if (equals == std::string_view::npos)
      {
        return { body, std::string_view(), false };
      }
      return { body.substr(0, equals), body.substr(equals + 1), true };
    }

    // 単位は省略でき、unitが空なら単位を書けない
    bool readNumber(std::string_view item, std::string_view unit, bool allowNegative, double& number)
    {
      const std::size_t underscore = item.find('_');
      const std::string_view digits = item.substr(0, underscore);
      const char* last = digits.data() + digits.size();
      const auto [end, error] = std::from_chars(digits.data(), last, number);
      if (digits.empty() || error != std::errc() || end != last || !std::isfinite(number))
      {
        return false;
      }
      if (!allowNegative && number < 0.0)
      {
        return false;
      }
      if (underscore == std::string_view::npos)
      {
        return true;
      }
      return !unit.empty() && item.substr(underscore + 1) == unit;
    }

    // カンマで分け、前後の空白を除く
    std::vector<std::string_view> splitItems(std::string_view values)
    {
      std::vector<std::string_view> items;
      std::size_t start = 0;
      while (start <= values.size())
      {
        const std::size_t comma = std::min(values.find(',', start), values.size());
        items.push_back(trimSpaces(values.substr(start, comma - start)));
        start = comma + 1;
      }
      return items;
    }

    // 縁取りのタグ1つ分
    struct OutlineLayer
    {
      int width = 0;
      TextColor color{ 0x000000 };
    };

    // 太さを省くと1pxで、小数は切り捨てる
    // 色を省くとlayer.colorを変えない
    bool readOutline(const TagParts& parts, OutlineLayer& layer)
    {
      if (!parts.hasValue)
      {
        layer.width = 1;
        return true;
      }
      const std::vector<std::string_view> items = splitItems(parts.value);
      double width = 0.0;
      if (items.size() > 2 || !readNumber(items[0], "px", false, width) || width > maxOutline)
      {
        return false;
      }
      if (items.size() == 2 && !parseColor(items[1], layer.color))
      {
        return false;
      }
      layer.width = static_cast<int>(width);
      return true;
    }

    // 値を省略したときの既定値
    constexpr double defaultShake = 1.0;

    // 本家の揺れの40番
    constexpr TextCircle defaultCircle{ 2.0, 0.0, 20.0 };

    // 本家の揺れの43番(敵の吹き出し)
    constexpr TextCircle bubbleCircle{ 1.4, 30.0, 20.0 };

    // 本家のアズリエル登場時の名前
    constexpr TextAfterimage defaultAfterimage{ 24.0, 7 };

    // 省略した後ろの値は既定値のまま残す
    bool readCircle(const std::vector<std::string_view>& items, TextCircle& circle)
    {
      if (items.size() > 3)
      {
        return false;
      }
      if (!items.empty() && !readNumber(items[0], "px", false, circle.radius))
      {
        return false;
      }
      if (items.size() > 1 && !readNumber(items[1], "deg", true, circle.letterStep))
      {
        return false;
      }
      return items.size() <= 2 || readNumber(items[2], "deg", true, circle.turn);
    }

    bool readAfterimage(const std::vector<std::string_view>& items, TextAfterimage& look)
    {
      if (items.size() > 2)
      {
        return false;
      }
      if (!items.empty() && !readNumber(items[0], "px", false, look.spread))
      {
        return false;
      }
      if (items.size() < 2)
      {
        return true;
      }
      // 枚数の小数は切り捨てる
      double layers = 0.0;
      if (!readNumber(items[1], "", false, layers) || layers < 1.0 || layers >= maxAfterimageLayers + 1.0)
      {
        return false;
      }
      look.layers = static_cast<int>(layers);
      return true;
    }

    // 一番下はタグのない部分の値なので取り除かない
    // 取り除けなければfalseを返す
    template <class T>
    bool popOpened(std::vector<T>& stack)
    {
      if (stack.size() <= 1)
      {
        return false;
      }
      stack.pop_back();
      return true;
    }

    // 文字の色のタグ1つ分
    struct ColorLayer
    {
      TextColor color;

      // [color=red]ならcolor、[red]ならred
      std::string_view closingName;
    };

    struct MarkupReader
    {
      TextScript script;

      // 次の文字の前に入れる[wait]の合計
      // 文字を足すたびに空に戻す
      TextDelay pending;

      // 開いたタグの値を積み、重ねたときは内側の値を使う

      // 一番下は値のない要素で、フォントの速さを使うことを表す
      // 0はその部分を一度に出すことを表す
      std::vector<std::optional<double>> speeds;

      // フォントの設定
      TextStyle baseStyle;

      // 開いたままの数で、重ねたときは全て閉じるまで効かせる
      int boldDepth = 0;
      int italicDepth = 0;
      int underlineDepth = 0;
      int strikethroughDepth = 0;
      int bubbleDepth = 0;

      // 一番下はフォントの設定
      std::vector<OutlineLayer> outlines;
      std::vector<ColorLayer> colors;
      std::vector<double> sizes;

      // 一番下は演出なし
      std::vector<double> shakes;
      std::vector<TextCircle> circles;
      std::vector<TextAfterimage> afterimages;

      // 1文字目の前には間隔を空けない
      bool hasLetter = false;

      // 警告の文に使う
      std::string_view markup;

      std::span<const TextValue> values;
      std::size_t nextValue = 0;

      // タグの中も含めた{}の数
      std::size_t placeholders = 0;

      // 値が残っていなければ{}をそのまま描く
      void addValue()
      {
        ++placeholders;
        if (nextValue >= values.size())
        {
          addLetter(U'{');
          addLetter(U'}');
          return;
        }
        const TextValue& value = values[nextValue++];
        if (value.isColor)
        {
          warnMarkup("a Color can be put only in {} inside a tag", markup);
          return;
        }
        // 値の中の[と]はタグとして読まない
        std::size_t index = 0;
        while (index < value.text.size())
        {
          addLetter(nextCodepoint(value.text, index));
        }
      }

      // {}を色の#RRGGBBに置き換える
      // 色でない値か足りない値があればfalseを返す
      bool fillTagValues(std::string_view body, std::string& filled)
      {
        bool usable = true;
        std::size_t start = 0;
        while (true)
        {
          const std::size_t open = body.find("{}", start);
          if (open == std::string_view::npos)
          {
            filled += body.substr(start);
            return usable;
          }
          filled += body.substr(start, open - start);
          start = open + 2;
          ++placeholders;

          // 足りない値は最後に{}の数の警告で知らせる
          if (nextValue >= values.size())
          {
            usable = false;
            continue;
          }
          const TextValue& value = values[nextValue++];
          if (!value.isColor)
          {
            warnMarkup("only a Color can be put in {} inside a tag", body);
            usable = false;
            continue;
          }
          constexpr char digits[] = "0123456789ABCDEF";
          filled += '#';
          for (int shift = 20; shift >= 0; shift -= 4)
          {
            filled += digits[(value.rgb >> shift) & 0xF];
          }
        }
      }

      [[nodiscard]] TextStyle currentStyle() const
      {
        TextStyle style;
        style.bold = baseStyle.bold || boldDepth > 0;
        style.italic = baseStyle.italic || italicDepth > 0;
        style.underline = baseStyle.underline || underlineDepth > 0;
        style.strikethrough = baseStyle.strikethrough || strikethroughDepth > 0;
        style.outline = outlines.back().width;
        style.outlineColor = outlines.back().color;
        style.color = colors.back().color;
        style.size = sizes.back();
        style.shake = shakes.back();
        style.circle = circles.back();
        if (bubbleDepth > 0)
        {
          style.bubble = bubbleCircle;
        }
        style.afterimage = afterimages.back();
        return style;
      }

      // 値を持たないタグでなければnullptr
      int* depthOf(std::string_view name)
      {
        if (name == "bold")
        {
          return &boldDepth;
        }
        if (name == "italic")
        {
          return &italicDepth;
        }
        if (name == "underline")
        {
          return &underlineDepth;
        }
        if (name == "strikethrough")
        {
          return &strikethroughDepth;
        }
        if (name == "bubble")
        {
          return &bubbleDepth;
        }
        return nullptr;
      }

      void addLetter(char32_t letter)
      {
        if (letter == U'\r')
        {
          return;
        }
        // 改行は間隔を空けない
        TextDelay delay = pending;
        pending = TextDelay{};
        if (letter != U'\n')
        {
          if (hasLetter)
          {
            if (speeds.back().has_value())
            {
              delay.pace = TextPace::tagged;
              delay.lettersPerSecond = *speeds.back();
            }
            else
            {
              delay.pace = TextPace::font;
            }
          }
          hasLetter = true;
        }
        script.letters.push_back(letter);
        script.delays.push_back(delay);
        script.styles.push_back(currentStyle());
      }

      // closingNameで閉じる色のうち最後に開いたものを取り除き、その後に開いた色は残す
      // 見つからなければfalseを返す
      bool closeColor(std::string_view closingName)
      {
        // 一番下はフォントの設定なので探さない
        for (std::size_t index = colors.size() - 1; index > 0; --index)
        {
          if (colors[index].closingName == closingName)
          {
            colors.erase(colors.begin() + static_cast<std::ptrdiff_t>(index));
            return true;
          }
        }
        return false;
      }

      // [color=red]は[/color]だけで、[red]は[/red]だけで閉じる
      void applyClosingTag(std::string_view body)
      {
        const std::string_view name = body.substr(1);
        bool closed = false;
        if (name == "color" || findColorName(name) != nullptr)
        {
          closed = closeColor(name);
        }
        else if (name == "speed")
        {
          closed = popOpened(speeds);
        }
        else if (name == "size")
        {
          closed = popOpened(sizes);
        }
        else if (name == "outline")
        {
          closed = popOpened(outlines);
        }
        else if (name == "shake")
        {
          closed = popOpened(shakes);
        }
        else if (name == "circle")
        {
          closed = popOpened(circles);
        }
        else if (name == "afterimage")
        {
          closed = popOpened(afterimages);
        }
        else if (int* depth = depthOf(name))
        {
          closed = *depth > 0;
          if (closed)
          {
            --*depth;
          }
        }
        else
        {
          warnMarkup(name == "wait" ? "[wait] has no closing tag" : "unknown tag", body);
          return;
        }
        if (!closed)
        {
          warnMarkup("closing tag without opening tag", body);
        }
      }

      // bodyは角括弧の内側
      void applyTag(std::string_view body)
      {
        if (!body.empty() && body.front() == '/')
        {
          applyClosingTag(body);
          return;
        }

        // 名前だけの[red]と[rainbow]
        if (const ColorName* named = findColorName(body))
        {
          colors.push_back({ named->color, named->name });
          return;
        }

        const TagParts parts = splitTag(body);
        const std::string_view name = parts.name;

        if (name == "color")
        {
          TextColor parsed;
          if (!parts.hasValue || !parseColor(parts.value, parsed))
          {
            warnMarkup("[color] needs a color like white or #FFFFFF", body);
            return;
          }
          colors.push_back({ parsed, "color" });
          return;
        }

        if (name == "speed")
        {
          if (parts.hasValue && parts.value == "instant")
          {
            speeds.push_back(0.0);
            return;
          }
          // 0はFont::setSpeed()と同じく受け付けない
          double number = 0.0;
          std::string_view unit;
          if (!parts.hasValue || !splitValue(parts.value, number, unit) || !(unit.empty() || unit == "lps") || !(number > 0.0))
          {
            warnMarkup("[speed] needs a value greater than 0 like 15_lps, or instant", body);
            return;
          }
          speeds.push_back(number);
          return;
        }

        if (name == "wait")
        {
          double number = 0.0;
          std::string_view unit;
          if (!parts.hasValue || !splitValue(parts.value, number, unit))
          {
            warnMarkup("[wait] needs a value like 1_sec, 500_ms or 10_frames", body);
            return;
          }
          if (unit.empty() || unit == "sec" || unit == "ms")
          {
            const double scaled = number * (unit == "ms" ? 1'000'000.0 : 1'000'000'000.0);
            const std::int64_t nanoseconds = scaled >= static_cast<double>(maxNanoseconds) ? maxNanoseconds : std::llround(scaled);
            pending.waitNanoseconds = addClamped(pending.waitNanoseconds, nanoseconds, maxNanoseconds);
            return;
          }
          if (unit == "frames")
          {
            // フレーム数は整数に限る
            if (number != std::floor(number))
            {
              warnMarkup("[wait] in frames needs a whole number", body);
              return;
            }
            const std::int64_t frames = number >= static_cast<double>(maxFrames) ? maxFrames : static_cast<std::int64_t>(number);
            pending.waitFrames = addClamped(pending.waitFrames, frames, maxFrames);
            return;
          }
          warnMarkup("[wait] needs a value like 1_sec, 500_ms or 10_frames", body);
          return;
        }

        if (name == "size")
        {
          double number = 0.0;
          if (!parts.hasValue || !readNumber(parts.value, "px", false, number) || !(number > 0.0) || number > maxFontSize)
          {
            warnMarkup("[size] needs a value greater than 0 like 24_px", body);
            return;
          }
          sizes.push_back(number);
          return;
        }

        if (name == "outline")
        {
          // 色を省くと外側の縁の色を引き継ぐ
          OutlineLayer layer{ 0, outlines.back().color };
          if (!readOutline(parts, layer))
          {
            warnMarkup("[outline] needs a value like 2_px or 2_px,red", body);
            return;
          }
          outlines.push_back(layer);
          return;
        }

        const std::vector<std::string_view> items = parts.hasValue ? splitItems(parts.value) : std::vector<std::string_view>();

        if (name == "shake")
        {
          double amplitude = defaultShake;
          if (items.size() > 1 || (items.size() == 1 && !readNumber(items[0], "px", false, amplitude)))
          {
            warnMarkup("[shake] needs a value like 3_px", body);
            return;
          }
          shakes.push_back(amplitude);
          return;
        }

        if (name == "circle")
        {
          TextCircle circle = defaultCircle;
          if (!readCircle(items, circle))
          {
            warnMarkup("[circle] needs values like 2_px,10_deg,20_deg", body);
            return;
          }
          circles.push_back(circle);
          return;
        }

        if (name == "afterimage")
        {
          TextAfterimage look = defaultAfterimage;
          if (!readAfterimage(items, look))
          {
            warnMarkup("[afterimage] needs values like 24_px,7", body);
            return;
          }
          afterimages.push_back(look);
          return;
        }

        if (int* depth = depthOf(name))
        {
          if (parts.hasValue)
          {
            warnMarkup("this tag takes no value", body);
            return;
          }
          ++*depth;
          return;
        }

        // 知らないタグは読み飛ばす
        warnMarkup("unknown tag", body);
      }
    };
  }

  TextScript parseTextMarkup(std::string_view text, const TextStyle& baseStyle, std::span<const TextValue> values, bool checkValueCount)
  {
    MarkupReader reader;
    reader.speeds.push_back(std::nullopt);
    reader.baseStyle = baseStyle;
    reader.outlines.push_back({ baseStyle.outline, baseStyle.outlineColor });
    reader.colors.push_back({ baseStyle.color, std::string_view() });
    reader.sizes.push_back(baseStyle.size);
    reader.shakes.push_back(0.0);
    reader.circles.push_back(TextCircle{});
    reader.afterimages.push_back(TextAfterimage{});
    reader.markup = text;
    reader.values = values;

    std::size_t index = 0;
    while (index < text.size())
    {
      const char current = text[index];
      const bool doubled = index + 1 < text.size() && text[index + 1] == current;

      // [[と]]は角括弧そのもの、{{と}}は波括弧そのものを表す
      if ((current == '[' || current == ']' || current == '{' || current == '}') && doubled)
      {
        reader.addLetter(static_cast<char32_t>(current));
        index += 2;
        continue;
      }

      // {}には次の値を入れる
      if (current == '{' && index + 1 < text.size() && text[index + 1] == '}')
      {
        reader.addValue();
        index += 2;
        continue;
      }

      if (current == '[')
      {
        const std::size_t close = text.find(']', index + 1);
        if (close == std::string_view::npos)
        {
          // 閉じていない[は文字として描く
          warnMarkup("'[' is not closed. Write [[ to show '['", text.substr(index));
          reader.addLetter(U'[');
          ++index;
          continue;
        }
        const std::string_view body = text.substr(index + 1, close - index - 1);
        index = close + 1;
        if (body.find("{}") == std::string_view::npos)
        {
          reader.applyTag(body);
          continue;
        }
        // 色を入れられなかったタグは無視する
        std::string filled;
        if (reader.fillTagValues(body, filled))
        {
          reader.applyTag(filled);
        }
        continue;
      }

      // 対のない]、{、}も文字として描く
      reader.addLetter(nextCodepoint(text, index));
    }

    if (checkValueCount && reader.placeholders != values.size())
    {
      warnMarkup("the number of {} and the number of values do not match", text);
    }

    reader.script.end = reader.pending;
    return reader.script;
  }

  double clampFontSize(double size)
  {
    if (!(size > 0.0))
    {
      return 0.0;
    }
    return std::min(size, maxFontSize);
  }

  double delayFrames(const TextDelay& delay, double fontSpeed, int fps)
  {
    const double rate = fps > 0 ? static_cast<double>(fps) : 1.0;
    double frames = static_cast<double>(delay.waitFrames) + static_cast<double>(delay.waitNanoseconds) * rate / static_cast<double>(nanosecondsPerSecond);

    // 1秒にlps文字なら、1文字の間隔は処理の周期rate / lps回分
    double lettersPerSecond = 0.0;
    if (delay.pace == TextPace::font)
    {
      lettersPerSecond = fontSpeed;
    }
    else if (delay.pace == TextPace::tagged)
    {
      lettersPerSecond = delay.lettersPerSecond;
    }
    if (lettersPerSecond > 0.0 && std::isfinite(lettersPerSecond))
    {
      frames += rate / lettersPerSecond;
    }
    return frames;
  }
}
