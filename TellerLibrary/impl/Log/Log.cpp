#include <Teller/Log/Log.hpp>

#include <Asset/AssetFiles.hpp>
#include <Log/LogBus.hpp>
#include <Log/LogState.hpp>
#include <Log/LogWindow.hpp>
#include <Loop/ClockInternal.hpp>
#include <Text/FontFile.hpp>
#include <Text/TextMarkup.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// Windows.hのマクロに書き換えられることを防ぐため、maxとminに括弧を付けること

namespace Teller::Internal
{
  namespace
  {
    // 別のcppのグローバル変数の初期化と破棄からも使われるので、newで作って消さない
    struct LogRegistry
    {
      std::vector<LogState*> logs;

      // 差し替える前のSDL3のログの出力先
      bool hookInstalled = false;
      SDL_LogOutputFunction previousOutput = nullptr;
      void* previousUserdata = nullptr;
    };

    LogRegistry& registry()
    {
      static LogRegistry* instance = new LogRegistry();
      return *instance;
    }

    // 0の方向へ切り捨てる
    // NaN、無限大、intに収まらない値は空を返す
    std::optional<int> intPx(Pixels length)
    {
      const double px = length.value();
      // 切り捨ててintの端になる値までを受け付ける
      const double lower = static_cast<double>((std::numeric_limits<int>::min)()) - 1.0;
      const double upper = static_cast<double>((std::numeric_limits<int>::max)()) + 1.0;
      // NaNは比較が常にfalseになるのでここで弾かれる
      if (!(px > lower && px < upper))
      {
        return std::nullopt;
      }
      return static_cast<int>(px);
    }

    // 受け付けない値は警告を出してfalseを返す
    // 警告は関数ごと、理由ごとに1回出す
    bool acceptSize([[maybe_unused]] const char* function, Pixels length, int& out, [[maybe_unused]] bool& warnedNotInt, [[maybe_unused]] bool& warnedNotPositive)
    {
      const std::optional<int> px = intPx(length);
      if (!px)
      {
#ifndef NDEBUG
        if (!warnedNotInt)
        {
          warnedNotInt = true;
          SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: %s() needs a value that fits in int, but %g was given, so nothing is changed", function, length.value());
        }
#endif
        return false;
      }
      if (*px <= 0)
      {
#ifndef NDEBUG
        if (!warnedNotPositive)
        {
          warnedNotPositive = true;
          SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: %s() needs a size greater than 0, but %g was given, so nothing is changed", function, length.value());
        }
#endif
        return false;
      }
      out = *px;
      return true;
    }

#if TELLER_LOG_ENABLED
    struct LoadedFont
    {
      std::vector<unsigned char> bytes;

      // 1emに対する行の高さの比
      double heightRatio = 1.0;
    };

    // 読めなかったときは警告を出して空を返す
    // 警告は理由ごとに1回出す
    std::optional<LoadedFont> loadFont(const std::string& path)
    {
      std::size_t size = 0;
      void* loaded = SDL_LoadFile(path.c_str(), &size);
      if (loaded == nullptr)
      {
#ifndef NDEBUG
        static bool warned = false;
        if (!warned)
        {
          warned = true;
          SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: setFont() failed to load %s: %s", path.c_str(), SDL_GetError());
        }
#endif
        return std::nullopt;
      }
      const auto* begin = static_cast<const unsigned char*>(loaded);
      LoadedFont font;
      font.bytes.assign(begin, begin + size);
      SDL_free(loaded);

      // Dear ImGuiはフォントでないファイルを渡すとassertで止まるので、先に確かめる
      // lineMetrics()は整数に丸めるので、大きいサイズで測って割る
      constexpr double measuredSize = 100'000.0;
      const std::unique_ptr<FontFile> file = FontFile::open(font.bytes);
      const int height = file != nullptr ? file->lineMetrics(measuredSize).height : 0;
      if (height <= 0)
      {
#ifndef NDEBUG
        static bool warned = false;
        if (!warned)
        {
          warned = true;
          SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: setFont() failed because %s is not a TrueType or OpenType font", path.c_str());
        }
#endif
        return std::nullopt;
      }
      font.heightRatio = height / measuredSize;
      return font;
    }

    void trimLines(LogState& state)
    {
      while (state.lines.size() > static_cast<std::size_t>(state.maxLines))
      {
        state.lines.pop_front();
        ++state.droppedLines;
      }
    }

    void appendText(LogState& state, std::string_view text)
    {
      const std::uint64_t now = currentLogMs();
      for (const char c : text)
      {
        LogLine& line = state.lines.back();
        if (!line.hasTime)
        {
          line.ms = now;
          line.hasTime = true;
        }

        if (c == '\n')
        {
          state.lines.emplace_back();
        }
        else
        {
          line.text += c;
        }
      }
      trimLines(state);
    }

    // printf()の書式の、%から始まる指定1つ
    struct FormatSpec
    {
      // 書式の中での範囲
      std::size_t begin = 0;
      std::size_t end = 0;

      std::string flags;

      std::optional<int> width;
      std::optional<int> precision;

      // *と書かれ、数を値から読むならtrue
      bool widthFromValue = false;
      bool precisionFromValue = false;

      // hhなら1、hなら2で、値をこのバイト数に切り詰める
      // 0なら切り詰めない
      std::size_t shortBytes = 0;

      char conversion = '\0';

      [[nodiscard]] std::size_t valueCount() const
      {
        return (widthFromValue ? 1u : 0u) + (precisionFromValue ? 1u : 0u) + (conversion != '%' ? 1u : 0u);
      }
    };

    // 書かれていなければnumberを変えない
    // intに収まらないときはfalseを返す
    bool parseFormatNumber(std::string_view format, std::size_t& at, std::optional<int>& number)
    {
      const char* const begin = format.data() + at;
      const char* const end = format.data() + format.size();
      if (begin == end || *begin < '0' || *begin > '9')
      {
        return true;
      }
      int value = 0;
      const std::from_chars_result result = std::from_chars(begin, end, value);
      if (result.ec != std::errc())
      {
        return false;
      }
      number = value;
      at += static_cast<std::size_t>(result.ptr - begin);
      return true;
    }

    // beginは%の位置
    // 使えない書き方なら空を返す
    std::optional<FormatSpec> parseFormatSpec(std::string_view format, std::size_t begin)
    {
      FormatSpec spec;
      spec.begin = begin;
      std::size_t at = begin + 1;

      const auto peek = [&]
      {
        return at < format.size() ? format[at] : '\0';
      };
      const auto skip = [&](char expected)
      {
        if (peek() != expected)
        {
          return false;
        }
        ++at;
        return true;
      };

      if (skip('%'))
      {
        spec.conversion = '%';
        spec.end = at;
        return spec;
      }

      while (at < format.size() && std::string_view("-+ #0").find(format[at]) != std::string_view::npos)
      {
        spec.flags += format[at];
        ++at;
      }

      if (skip('*'))
      {
        spec.widthFromValue = true;
      }
      else if (!parseFormatNumber(format, at, spec.width))
      {
        return std::nullopt;
      }

      if (skip('.'))
      {
        if (skip('*'))
        {
          spec.precisionFromValue = true;
        }
        else
        {
          // 点だけで数がなければ0と同じ
          spec.precision = 0;
          if (!parseFormatNumber(format, at, spec.precision))
          {
            return std::nullopt;
          }
        }
      }

      // 値の型は分かっているので、hhとhの他は読み飛ばす
      bool wide = false;
      if (skip('h'))
      {
        spec.shortBytes = skip('h') ? 1 : 2;
      }
      else if (skip('l'))
      {
        wide = true;
        skip('l');
      }
      else if (!skip('j') && !skip('z') && !skip('t'))
      {
        skip('L');
      }

      spec.conversion = peek();
      if (spec.conversion == '\0' || std::string_view("diuoxXfFeEgGaAcsp").find(spec.conversion) == std::string_view::npos)
      {
        return std::nullopt;
      }
      // %lsと%lcはwchar_tの指定
      if (wide && (spec.conversion == 's' || spec.conversion == 'c'))
      {
        return std::nullopt;
      }
      spec.end = at + 1;
      return spec;
    }

    template <typename T>
    void appendWithSnprintf(std::string& out, const std::string& spec, T value)
    {
      const int length = std::snprintf(nullptr, 0, spec.c_str(), value);
      if (length <= 0)
      {
        return;
      }
      const std::size_t before = out.size();
      // 終端の'\0'の分も確保する
      out.resize(before + static_cast<std::size_t>(length) + 1);
      std::snprintf(out.data() + before, static_cast<std::size_t>(length) + 1, spec.c_str(), value);
      out.pop_back();
    }

    // widthに足りない分を空白で埋める
    void appendPadded(std::string& out, std::string_view text, const FormatSpec& spec)
    {
      const std::size_t width = static_cast<std::size_t>(spec.width.value_or(0));
      const std::size_t padding = width > text.size() ? width - text.size() : 0;
      const bool left = spec.flags.find('-') != std::string::npos;
      if (!left)
      {
        out.append(padding, ' ');
      }
      out += text;
      if (left)
      {
        out.append(padding, ' ');
      }
    }

    unsigned long long keepLowBytes(unsigned long long bits, std::size_t bytes)
    {
      return bytes >= sizeof(bits) ? bits : bits & ((1ull << (bytes * 8)) - 1);
    }

    void appendInteger(std::string& out, const std::string& prefix, const FormatSpec& spec, const LogFormatValue& value)
    {
      if (spec.conversion == 'd' || spec.conversion == 'i')
      {
        long long number = static_cast<long long>(value.bits);
        if (spec.shortBytes == 1)
        {
          number = static_cast<signed char>(value.bits);
        }
        else if (spec.shortBytes == 2)
        {
          number = static_cast<short>(value.bits);
        }
        else if (!value.isSigned && number < 0)
        {
          // long longに収まらない正の数
          appendWithSnprintf(out, prefix + "llu", value.bits);
          return;
        }
        appendWithSnprintf(out, prefix + "lld", number);
        return;
      }

      // Cではintより小さい型の値はintに広げて渡される
      const std::size_t bytes = spec.shortBytes != 0 ? spec.shortBytes : (std::max)(value.bytes, sizeof(int));
      appendWithSnprintf(out, prefix + "ll" + spec.conversion, keepLowBytes(value.bits, bytes));
    }

    // 値の種類が指定と合わなければ、何も足さずにfalseを返す
    bool appendFormatted(std::string& out, const FormatSpec& spec, const LogFormatValue& value)
    {
      using Kind = LogFormatValue::Kind;

      // snprintf()に渡す書式から、大きさの指定と種類の文字を除いたもの
      std::string prefix = "%" + spec.flags;
      if (spec.width)
      {
        prefix += std::to_string(*spec.width);
      }
      if (spec.precision)
      {
        prefix += "." + std::to_string(*spec.precision);
      }

      switch (spec.conversion)
      {
        case 's':
        {
          if (value.kind != Kind::text && value.kind != Kind::charPointer)
          {
            return false;
          }
          const std::size_t length = spec.precision ? static_cast<std::size_t>(*spec.precision) : std::string_view::npos;
          appendPadded(out, value.text.substr(0, length), spec);
          return true;
        }
        case 'c':
        {
          if (value.kind != Kind::integer)
          {
            return false;
          }
          const char letter = static_cast<char>(static_cast<unsigned char>(value.bits));
          appendPadded(out, std::string_view(&letter, 1), spec);
          return true;
        }
        case 'p':
        {
          if (value.kind != Kind::pointer && value.kind != Kind::charPointer)
          {
            return false;
          }
          appendWithSnprintf(out, prefix + "p", value.pointer);
          return true;
        }
        case 'd':
        case 'i':
        case 'u':
        case 'o':
        case 'x':
        case 'X':
        {
          if (value.kind != Kind::integer)
          {
            return false;
          }
          appendInteger(out, prefix, spec, value);
          return true;
        }
        // 小数の指定
        default:
        {
          double number = value.real;
          if (value.kind == Kind::integer)
          {
            number = value.isSigned ? static_cast<double>(static_cast<long long>(value.bits)) : static_cast<double>(value.bits);
          }
          else if (value.kind != Kind::real)
          {
            return false;
          }
          appendWithSnprintf(out, prefix + spec.conversion, number);
          return true;
        }
      }
    }

    // *に渡された値を読む
    // intに収まる整数でなければ空を返す
    std::optional<int> formatStarValue(const LogFormatValue& value)
    {
      const long long number = static_cast<long long>(value.bits);
      // INT_MINはstd::abs()で正の数に直せないので除く
      constexpr int limit = (std::numeric_limits<int>::max)();
      if (value.kind != LogFormatValue::Kind::integer || number < -limit || number > limit)
      {
        return std::nullopt;
      }
      return static_cast<int>(number);
    }

#ifndef NDEBUG
    const char* formatKindName(LogFormatValue::Kind kind)
    {
      switch (kind)
      {
        case LogFormatValue::Kind::integer:
        {
          return "an integer";
        }
        case LogFormatValue::Kind::real:
        {
          return "a number with a decimal point";
        }
        case LogFormatValue::Kind::pointer:
        {
          return "a pointer";
        }
        default:
        {
          return "a string";
        }
      }
    }

    // 警告が途中で改行されないよう、制御文字を置き換える
    std::string formatForWarning(std::string_view format)
    {
      std::string shown;
      for (const char c : format)
      {
        if (c == '\n')
        {
          shown += "\\n";
        }
        else
        {
          shown += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
        }
      }
      return shown;
    }
#endif

    // 間違いがあれば警告を出して空を返す
    // 警告は理由ごとに1回出す
    std::optional<std::string> formatLog(std::string_view format, std::span<const LogFormatValue> values)
    {
      std::vector<FormatSpec> specs;
      std::size_t needed = 0;
      for (std::size_t at = format.find('%'); at != std::string_view::npos; at = format.find('%', specs.back().end))
      {
        const std::optional<FormatSpec> spec = parseFormatSpec(format, at);
        if (!spec)
        {
#ifndef NDEBUG
          static bool warned = false;
          if (!warned)
          {
            warned = true;
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: printf() cannot use a %% in \"%s\", so nothing is printed (write %%%% to print a %%)", formatForWarning(format).c_str());
          }
#endif
          return std::nullopt;
        }
        needed += spec->valueCount();
        specs.push_back(*spec);
      }

      if (needed != values.size())
      {
#ifndef NDEBUG
        static bool warned = false;
        if (!warned)
        {
          warned = true;
          SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: printf() needs %d values for \"%s\", but got %d, so nothing is printed", static_cast<int>(needed), formatForWarning(format).c_str(), static_cast<int>(values.size()));
        }
#endif
        return std::nullopt;
      }

      std::string out;
      std::size_t copied = 0;
      std::size_t next = 0;
      for (FormatSpec& spec : specs)
      {
        out += format.substr(copied, spec.begin - copied);
        copied = spec.end;
        if (spec.conversion == '%')
        {
          out += '%';
          continue;
        }

        bool matched = true;
        if (spec.widthFromValue)
        {
          const std::optional<int> width = formatStarValue(values[next]);
          matched = width.has_value();
          if (matched)
          {
            // 負の幅は左寄せを表す
            spec.width = std::abs(*width);
            if (*width < 0)
            {
              spec.flags += '-';
            }
            ++next;
          }
        }
        if (matched && spec.precisionFromValue)
        {
          const std::optional<int> precision = formatStarValue(values[next]);
          matched = precision.has_value();
          if (matched)
          {
            // 負の桁数は省いたものとして扱う
            if (*precision >= 0)
            {
              spec.precision = precision;
            }
            ++next;
          }
        }
        matched = matched && appendFormatted(out, spec, values[next]);
        if (!matched)
        {
#ifndef NDEBUG
          static bool warned = false;
          if (!warned)
          {
            warned = true;
            const std::string written(format.substr(spec.begin, spec.end - spec.begin));
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: printf() cannot use %s for %s in \"%s\", so nothing is printed", formatKindName(values[next].kind), written.c_str(), formatForWarning(format).c_str());
          }
#endif
          return std::nullopt;
        }
        ++next;
      }
      out += format.substr(copied);
      return out;
    }

    const char* priorityPrefix(SDL_LogPriority priority)
    {
      switch (priority)
      {
        case SDL_LOG_PRIORITY_WARN:
        {
          return "WARN: ";
        }
        case SDL_LOG_PRIORITY_ERROR:
        {
          return "ERROR: ";
        }
        default:
        {
          return "CRITICAL: ";
        }
      }
    }

    // 元の出力先へ渡してから、警告とエラーをLogにも写す
    // SDL3はどのスレッドからでも呼ぶ
    void SDLCALL mirrorLogOutput([[maybe_unused]] void* userdata, int category, SDL_LogPriority priority, const char* message)
    {
      LogRegistry& logs = registry();
      if (logs.previousOutput != nullptr)
      {
        logs.previousOutput(logs.previousUserdata, category, priority, message);
      }

      // ライブラリの警告とエラーは全てアプリケーションの分類で出す
      if (category != SDL_LOG_CATEGORY_APPLICATION || priority < SDL_LOG_PRIORITY_WARN || message == nullptr)
      {
        return;
      }

      const std::lock_guard lock(logMutex());
      for (LogState* state : logs.logs)
      {
        if (!state->showWarnings)
        {
          continue;
        }
        // 改行前の行と混ざらないよう新しい行から始める
        if (!state->lines.back().text.empty())
        {
          appendText(*state, "\n");
        }
        appendText(*state, priorityPrefix(priority));
        appendText(*state, message);
        appendText(*state, "\n");
      }
    }

    void installLogHook()
    {
      LogRegistry& logs = registry();
      if (logs.hookInstalled)
      {
        return;
      }
      SDL_GetLogOutputFunction(&logs.previousOutput, &logs.previousUserdata);
      SDL_SetLogOutputFunction(mirrorLogOutput, nullptr);
      logs.hookInstalled = true;
    }
#endif
  }

  std::recursive_mutex& logMutex()
  {
    static std::recursive_mutex* instance = new std::recursive_mutex();
    return *instance;
  }

  // <format>の{}と同じ書き方にする
  void appendLogValue(std::string& out, bool value)
  {
    out += value ? "true" : "false";
  }

  void appendLogValue(std::string& out, char value)
  {
    out += value;
  }

  void appendLogValue(std::string& out, long long value)
  {
    std::format_to(std::back_inserter(out), "{}", value);
  }

  void appendLogValue(std::string& out, unsigned long long value)
  {
    std::format_to(std::back_inserter(out), "{}", value);
  }

  // doubleに広げると0.1fが0.10000000149011612と出るので分ける
  void appendLogValue(std::string& out, float value)
  {
    std::format_to(std::back_inserter(out), "{}", value);
  }

  void appendLogValue(std::string& out, double value)
  {
    std::format_to(std::back_inserter(out), "{}", value);
  }

  void appendLogValue(std::string& out, std::string_view value)
  {
    out += value;
  }

  bool deliverLogEvent([[maybe_unused]] const SDL_Event& event)
  {
#if TELLER_LOG_ENABLED
    SDL_Window* target = SDL_GetWindowFromEvent(&event);
    if (target == nullptr)
    {
      return false;
    }
    for (LogState* state : registry().logs)
    {
      if (state->handle != target)
      {
        continue;
      }
      if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
      {
        // プログラムは止めない
        closeLogWindow(*state);
      }
      else
      {
        handleLogWindowEvent(*state, event);
      }
      return true;
    }
#endif
    return false;
  }

  void renderLogs()
  {
#if TELLER_LOG_ENABLED
    for (LogState* state : registry().logs)
    {
      if (state->handle == nullptr)
      {
        continue;
      }
      const std::lock_guard lock(logMutex());
      renderLogWindow(*state);
    }
#endif
  }

  void disconnectLogs(const Window* window)
  {
    for (LogState* state : registry().logs)
    {
      if (state->window == window)
      {
        state->window = nullptr;
      }
    }
  }
}

namespace Teller
{
  // グローバル変数の初期化から呼ばれるので、SDL3は準備なしで使えるログの他には触れない
  Log::Log(const Window& window, Warnings warnings)
    : state_(std::make_unique<Internal::LogState>())
  {
    state_->window = &window;
    state_->showWarnings = warnings == Warnings::show;

    const std::lock_guard lock(Internal::logMutex());
    Internal::registry().logs.push_back(state_.get());
#if TELLER_LOG_ENABLED
    Internal::installLogHook();
#endif
  }

  Log::~Log()
  {
#if TELLER_LOG_ENABLED
    Internal::closeLogWindow(*state_);
#endif
    {
      const std::lock_guard lock(Internal::logMutex());
      std::vector<Internal::LogState*>& logs = Internal::registry().logs;
      logs.erase(std::remove(logs.begin(), logs.end(), state_.get()), logs.end());
    }
    if (state_->videoInitialized)
    {
      SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
  }

  void Log::open()
  {
#if TELLER_LOG_ENABLED
    if (state_->handle != nullptr)
    {
      return;
    }

    // 通知を処理するLoopCtrlがないとウインドウが固まる
    if (!Internal::isClockActive())
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: open() needs a LoopCtrl, but there is none, so nothing is changed");
      }
#endif
      return;
    }

    // 失敗したときはopenLogWindow()がエラーを出す
    static_cast<void>(Internal::openLogWindow(*state_));
#endif
  }

  void Log::close()
  {
#if TELLER_LOG_ENABLED
    Internal::closeLogWindow(*state_);
#endif
  }

  bool Log::isOpen() const
  {
    return state_->handle != nullptr;
  }

  std::string Log::getTitle() const
  {
    return state_->settings.title;
  }

  void Log::setTitle(std::string_view title)
  {
    state_->settings.title = title;
    if (state_->handle != nullptr)
    {
      SDL_SetWindowTitle(state_->handle, state_->settings.title.c_str());
    }
  }

  int Log::getWidth() const
  {
    int width = state_->settings.width;
    if (state_->handle != nullptr)
    {
      SDL_GetWindowSize(state_->handle, &width, nullptr);
    }
    return width;
  }

  int Log::getHeight() const
  {
    int height = state_->settings.height;
    if (state_->handle != nullptr)
    {
      SDL_GetWindowSize(state_->handle, nullptr, &height);
    }
    return height;
  }

  void Log::setWidth(Pixels width)
  {
    static bool warnedNotInt = false;
    static bool warnedNotPositive = false;
    static_cast<void>(Internal::acceptSize("setWidth", width, state_->settings.width, warnedNotInt, warnedNotPositive));
  }

  void Log::setHeight(Pixels height)
  {
    static bool warnedNotInt = false;
    static bool warnedNotPositive = false;
    static_cast<void>(Internal::acceptSize("setHeight", height, state_->settings.height, warnedNotInt, warnedNotPositive));
  }

  bool Log::isResizable() const
  {
    return state_->settings.resizable;
  }

  void Log::setResizable(bool resizable)
  {
    state_->settings.resizable = resizable;
    if (state_->handle != nullptr)
    {
      SDL_SetWindowResizable(state_->handle, resizable);
    }
  }

  bool Log::isAlwaysOnTop() const
  {
    return state_->settings.alwaysOnTop;
  }

  void Log::setAlwaysOnTop(bool alwaysOnTop)
  {
    state_->settings.alwaysOnTop = alwaysOnTop;
    if (state_->handle != nullptr)
    {
      SDL_SetWindowAlwaysOnTop(state_->handle, alwaysOnTop);
    }
  }

  int Log::getMaxLines() const
  {
    const std::lock_guard lock(Internal::logMutex());
    return state_->maxLines;
  }

  void Log::setMaxLines(int lines)
  {
    if (lines <= 0)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: setMaxLines() needs a number greater than 0, but %d was given, so nothing is changed", lines);
      }
#endif
      return;
    }
    const std::lock_guard lock(Internal::logMutex());
    state_->maxLines = lines;
#if TELLER_LOG_ENABLED
    Internal::trimLines(*state_);
#endif
  }

  bool Log::isShowTime() const
  {
    return state_->showTime;
  }

  void Log::setShowTime(bool show)
  {
    state_->showTime = show;
  }

  bool Log::isShowWarnings() const
  {
    const std::lock_guard lock(Internal::logMutex());
    return state_->showWarnings;
  }

  void Log::setShowWarnings(bool show)
  {
    const std::lock_guard lock(Internal::logMutex());
    state_->showWarnings = show;
  }

  bool Log::isForward() const
  {
    return state_->forward;
  }

  void Log::setForward(bool forward)
  {
    state_->forward = forward;
#if TELLER_LOG_ENABLED
    // 以後の離した通知は渡さない
    if (!forward)
    {
      Internal::releaseForwardedKeys(*state_);
    }
#endif
  }

  void Log::setFont([[maybe_unused]] AssetPath path)
  {
#if TELLER_LOG_ENABLED
    // 実行ファイルの隣になければ、パスを書いたcppのフォルダから探す
    const std::filesystem::path sourceDirectory = Internal::toPath(path.location().file_name()).parent_path();
    std::optional<Internal::LoadedFont> font = Internal::loadFont(Internal::resolveAssetPath(Internal::toPath(path.path()), sourceDirectory));
    if (!font)
    {
      return;
    }

    // 前のフォントはapplyLogFont()までDear ImGuiが参照するので、fontに移して後で解放する
    std::swap(state_->fontBytes, font->bytes);
    state_->fontHeightRatio = font->heightRatio;
    if (!state_->textSizeChosen)
    {
      state_->textSize = Internal::loadedTextSize;
    }
    Internal::applyLogFont(*state_);
#endif
  }

  double Log::getTextSize() const
  {
    return state_->textSize;
  }

  void Log::setTextSize(Pixels size)
  {
    const double px = size.value();
    if (!std::isfinite(px))
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: setTextSize() needs a finite number, but %g was given, so nothing is changed", px);
      }
#endif
      return;
    }
    // 受け付ける範囲はTeller::FontのsetSize()と同じ
    if (px <= 0.0 || px > Internal::maxFontSize)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: setTextSize() needs a value greater than 0 and up to 1000, but %g was given, so nothing is changed", px);
      }
#endif
      return;
    }

    state_->textSizeChosen = true;
    // 同じ値ならフォントを作り直さない
    if (px == state_->textSize)
    {
      return;
    }
    state_->textSize = px;
#if TELLER_LOG_ENABLED
    Internal::applyLogFont(*state_);
#endif
  }

  void Log::write([[maybe_unused]] std::string_view text)
  {
#if TELLER_LOG_ENABLED
    const std::lock_guard lock(Internal::logMutex());
    Internal::appendText(*state_, text);
#endif
  }

  void Log::writeFormat([[maybe_unused]] std::string_view format, [[maybe_unused]] std::span<const Internal::LogFormatValue> values)
  {
#if TELLER_LOG_ENABLED
    if (const std::optional<std::string> text = Internal::formatLog(format, values))
    {
      write(*text);
    }
#endif
  }
}
