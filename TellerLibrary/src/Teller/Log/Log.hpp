#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Units/Pixels.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <memory>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

// リリースビルドでのLogの有効化
// ライブラリとModで同じ値が必須
#ifndef USE_TELLER_LOG_IN_RELEASE
#define USE_TELLER_LOG_IN_RELEASE false
#endif

#if !defined(NDEBUG) || USE_TELLER_LOG_IN_RELEASE
#define TELLER_LOG_ENABLED true
#else
#define TELLER_LOG_ENABLED false
#endif

namespace Teller {
class Window;

namespace Internal {
struct LogState;
struct LogAccess;

// 文字列リテラル専用
class LogFontPath {
public:
  template <std::size_t N>
  consteval LogFontPath(
      const char (&path)[N],
      std::source_location location = std::source_location::current())
      : path_(path, N - 1), location_(location)
#if TELLER_LOG_ENABLED
        ,
        embedded_(findEmbeddedAsset(path_, location.file_name()))
#endif
  {
  }

  // char配列の変数を拒否
  template <std::size_t N> LogFontPath(char (&path)[N]) = delete;

  [[nodiscard]] constexpr std::string_view path() const noexcept {
    return path_;
  }

  [[nodiscard]] constexpr const std::source_location &
  location() const noexcept {
    return location_;
  }

  // 未埋め込みならnullptr
  [[nodiscard]] constexpr const EmbeddedAsset *embedded() const noexcept {
    return embedded_;
  }

private:
  std::string_view path_;
  std::source_location location_;
  // メモリ配置の統一用
  const EmbeddedAsset *embedded_ = nullptr;
};

// std::formatの{}と同じ形式
void appendLogValue(std::string &out, bool value);
void appendLogValue(std::string &out, char value);
void appendLogValue(std::string &out, long long value);
void appendLogValue(std::string &out, unsigned long long value);
void appendLogValue(std::string &out, float value);
void appendLogValue(std::string &out, double value);
void appendLogValue(std::string &out, std::string_view value);

// nullptrを除外
template <typename T>
concept LogValue = (std::is_arithmetic_v<std::remove_cvref_t<T>> ||
                    std::convertible_to<const T &, std::string_view>) &&
                   !std::same_as<std::remove_cvref_t<T>, std::nullptr_t>;

template <LogValue T> void appendLogValueOf(std::string &out, const T &value) {
  using Plain = std::remove_cvref_t<T>;
  if constexpr (std::is_pointer_v<std::decay_t<T>>) {
    const char *text = value;
    appendLogValue(out, text == nullptr ? std::string_view("(null)")
                                        : std::string_view(text));
  } else if constexpr (std::convertible_to<const T &, std::string_view>) {
    appendLogValue(out, std::string_view(value));
  } else if constexpr (std::same_as<Plain, bool> || std::same_as<Plain, char>) {
    appendLogValue(out, value);
  } else if constexpr (std::floating_point<Plain>) {
    if constexpr (std::same_as<Plain, float>) {
      appendLogValue(out, value);
    } else {
      appendLogValue(out, static_cast<double>(value));
    }
  } else if constexpr (std::is_signed_v<Plain>) {
    appendLogValue(out, static_cast<long long>(value));
  } else {
    appendLogValue(out, static_cast<unsigned long long>(value));
  }
}

// printf()の引数1つ
struct LogFormatValue {
  enum class Kind {
    integer,
    real,
    text,
    charPointer, // %sと%p
    pointer,
  };

  Kind kind = Kind::integer;
  unsigned long long bits = 0; // 負の数は符号拡張
  bool isSigned = false;
  std::size_t bytes = 0; // 元の型のサイズ
  double real = 0.0;
  std::string_view text;
  const void *pointer = nullptr;
};

// print()の対応型とポインタ
template <typename T>
concept LogFormattable =
    LogValue<T> || std::convertible_to<const T &, const void *>;

template <LogFormattable T>
[[nodiscard]] LogFormatValue logFormatValueOf(const T &value) {
  using Kind = LogFormatValue::Kind;
  LogFormatValue result;
  if constexpr (std::floating_point<T>) {
    result.kind = Kind::real;
    result.real = static_cast<double>(value);
  } else if constexpr (std::is_arithmetic_v<T>) {
    result.kind = Kind::integer;
    result.bits = static_cast<unsigned long long>(value);
    result.isSigned = std::is_signed_v<T>;
    result.bytes = sizeof(T);
  } else if constexpr (LogValue<T> && std::is_pointer_v<std::decay_t<T>>) {
    const char *text = value;
    result.kind = Kind::charPointer;
    result.text =
        text == nullptr ? std::string_view("(null)") : std::string_view(text);
    result.pointer = text;
  } else if constexpr (LogValue<T>) {
    result.kind = Kind::text;
    result.text = value;
  } else {
    result.kind = Kind::pointer;
    result.pointer = value;
  }
  return result;
}
} // namespace Internal

// ログウインドウ
// リリースビルドでは既定で無効
class Log {
public:
  explicit Log(const Window &window);
  virtual ~Log();

  Log(const Log &) = delete;
  Log &operator=(const Log &) = delete;

  virtual void open();  // 開く前の出力も表示
  virtual void close(); // 出力は保持

  [[nodiscard]] virtual bool isOpen() const;

  [[nodiscard]] virtual std::string getTitle() const;
  virtual void setTitle(std::string_view title);

  // 閉じている間は次回の値
  [[nodiscard]] virtual int getWidth() const;
  [[nodiscard]] virtual int getHeight() const;

  // 次回のopen()で反映
  virtual void setWidth(Pixels width);
  virtual void setHeight(Pixels height);

  // 手動リサイズの可否
  [[nodiscard]] virtual bool isResizable() const;
  virtual void setResizable(bool resizable);
  // boolの誤渡し防止
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setResizable(T) = delete;

  [[nodiscard]] virtual bool isAlwaysOnTop() const;
  virtual void setAlwaysOnTop(bool alwaysOnTop);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setAlwaysOnTop(T) = delete;

  // 超過時は古い行から削除
  [[nodiscard]] virtual int getMaxLines() const;
  virtual void setMaxLines(int lines);

  // 行頭の時刻表示
  [[nodiscard]] virtual bool isShowTime() const;
  virtual void setShowTime(bool show);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setShowTime(T) = delete;

  // ライブラリの警告の転送
  [[nodiscard]] virtual bool isShowWarnings() const;
  virtual void setShowWarnings(bool show);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setShowWarnings(T) = delete;

  // キー入力のKeyboardへの転送
  [[nodiscard]] virtual bool isForward() const;
  virtual void setForward(bool forward);
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setForward(T) = delete;

  // 既定のフォントは日本語非対応
  virtual void setFont(Internal::LogFontPath path);

  // setFont()後の既定値は16
  [[nodiscard]] virtual double getTextSize() const;
  virtual void setTextSize(Pixels size); // 0より大きく1000以下

  // std::formatの{}と同じ形式
  // 対応シーケンス: 色・装飾・\x1b[2J・\x1b[K・\r
  template <Internal::LogValue... Values> void print(const Values &...values) {
    std::string text;
    (Internal::appendLogValueOf(text, values), ...);
    write(text);
  }

  template <Internal::LogValue... Values>
  void println(const Values &...values) {
    std::string text;
    (Internal::appendLogValueOf(text, values), ...);
    text += '\n';
    write(text);
  }

  // Cのprintfと同じ形式(%n・%ls・%lcは非対応)
  // %sはstd::stringも可
  template <Internal::LogFormattable... Values>
  void printf(std::string_view format, const Values &...values) {
    const std::array<Internal::LogFormatValue, sizeof...(Values)> list{
        Internal::logFormatValueOf(values)...};
    writeFormat(format, list);
  }

private:
  friend struct Internal::LogAccess;

  void write(std::string_view text);
  void writeFormat(std::string_view format,
                   std::span<const Internal::LogFormatValue> values);

  std::unique_ptr<Internal::LogState> state_;
};
} // namespace Teller
