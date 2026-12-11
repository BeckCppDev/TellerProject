#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Units/Pixels.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace Teller
{
  class Window;

  namespace Internal
  {
    struct LogState;
    struct LogAccess;

    // <format>の{}と同じ書き方でoutに足す
    // 公開ヘッダーで<format>を読み込まないようcppに置く
    void appendLogValue(std::string& out, bool value);
    void appendLogValue(std::string& out, char value);
    void appendLogValue(std::string& out, long long value);
    void appendLogValue(std::string& out, unsigned long long value);
    void appendLogValue(std::string& out, float value);
    void appendLogValue(std::string& out, double value);
    void appendLogValue(std::string& out, std::string_view value);

    // 数と文字列だけを受け付ける
    // nullptrはstd::string_viewに変換できてしまうので除く
    template <typename T>
    concept LogValue = (std::is_arithmetic_v<std::remove_cvref_t<T>> || std::convertible_to<const T&, std::string_view>) && !std::same_as<std::remove_cvref_t<T>, std::nullptr_t>;

    // 整数はlong longかunsigned long longに、long doubleはdoubleに広げる
    template <LogValue T>
    void appendLogValueOf(std::string& out, const T& value)
    {
      using Plain = std::remove_cvref_t<T>;
      if constexpr (std::is_pointer_v<std::decay_t<T>>)
      {
        const char* text = value;
        appendLogValue(out, text == nullptr ? std::string_view("(null)") : std::string_view(text));
      }
      else if constexpr (std::convertible_to<const T&, std::string_view>)
      {
        appendLogValue(out, std::string_view(value));
      }
      else if constexpr (std::same_as<Plain, bool> || std::same_as<Plain, char>)
      {
        appendLogValue(out, value);
      }
      else if constexpr (std::floating_point<Plain>)
      {
        if constexpr (std::same_as<Plain, float>)
        {
          appendLogValue(out, value);
        }
        else
        {
          appendLogValue(out, static_cast<double>(value));
        }
      }
      else if constexpr (std::is_signed_v<Plain>)
      {
        appendLogValue(out, static_cast<long long>(value));
      }
      else
      {
        appendLogValue(out, static_cast<unsigned long long>(value));
      }
    }

    // printf()に渡された値1つ
    struct LogFormatValue
    {
      enum class Kind
      {
        integer,
        real,
        text,
        // const char*で、%sと%pの両方に使える
        charPointer,
        pointer,
      };

      Kind kind = Kind::integer;

      // 負の数は64bitに符号拡張して入れる
      unsigned long long bits = 0;
      bool isSigned = false;

      // 元の整数の型のバイト数
      std::size_t bytes = 0;

      double real = 0.0;
      std::string_view text;
      const void* pointer = nullptr;
    };

    // print()に渡せるものに加えて、%pのためにポインタも受け付ける
    template <typename T>
    concept LogFormattable = LogValue<T> || std::convertible_to<const T&, const void*>;

    template <LogFormattable T>
    [[nodiscard]] LogFormatValue logFormatValueOf(const T& value)
    {
      using Kind = LogFormatValue::Kind;
      LogFormatValue result;
      if constexpr (std::floating_point<T>)
      {
        result.kind = Kind::real;
        result.real = static_cast<double>(value);
      }
      else if constexpr (std::is_arithmetic_v<T>)
      {
        result.kind = Kind::integer;
        result.bits = static_cast<unsigned long long>(value);
        result.isSigned = std::is_signed_v<T>;
        result.bytes = sizeof(T);
      }
      else if constexpr (LogValue<T> && std::is_pointer_v<std::decay_t<T>>)
      {
        const char* text = value;
        result.kind = Kind::charPointer;
        result.text = text == nullptr ? std::string_view("(null)") : std::string_view(text);
        result.pointer = text;
      }
      else if constexpr (LogValue<T>)
      {
        result.kind = Kind::text;
        result.text = value;
      }
      else
      {
        result.kind = Kind::pointer;
        result.pointer = value;
      }
      return result;
    }
  }

  // ライブラリの警告をLogに写すか
  enum class Warnings
  {
    show,
    hide,
  };

  // ログを出すウインドウ
  // open()を呼ぶまで画面に出ず、つなぎ先のWindowの開閉とは連動しない
  // リリースビルドでは何もしない
  // ライブラリをUSE_TELLER_LOG_IN_RELEASEをtrueにしてビルドすると、リリースビルドでも動く
  class Log
  {
  public:
    // windowの参照を保存するだけなので、windowはopen()の前でもよい
    explicit Log(const Window& window, Warnings warnings = Warnings::show);
    virtual ~Log();

    Log(const Log&) = delete;
    Log& operator=(const Log&) = delete;

    // 開く前に出したものも見える
    // 既に開いているときは何もしない
    // LoopCtrlがないときは、警告を出して何もしない
    virtual void open();

    // 出したものは消えない
    // バツを押したときも同じく閉じるだけで、プログラムは終了しない
    virtual void close();

    [[nodiscard]] virtual bool isOpen() const;

    // 最初は"Log"
    [[nodiscard]] virtual std::string getTitle() const;

    virtual void setTitle(std::string_view title);

    // 開いている間は実際の値を、閉じている間は次に開くときの値を返す
    [[nodiscard]] virtual int getWidth() const;
    [[nodiscard]] virtual int getHeight() const;

    // 次にopen()で開くときの大きさで、開いている間は今の大きさを変えない
    // 最初は80文字×24行が入る大きさ
    // 0以下、NaN、無限大、intに収まらない値は警告を出して何もしない
    virtual void setWidth(Pixels width);
    virtual void setHeight(Pixels height);

    // プレイヤーがウインドウの端を掴んで大きさを変えられるか
    // 最初はtrue
    [[nodiscard]] virtual bool isResizable() const;
    virtual void setResizable(bool resizable);
    // 番号などの数がtrueやfalseとして扱われないよう、bool以外を渡すとコンパイルエラーにする
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setResizable(T) = delete;

    // 最初はfalse
    [[nodiscard]] virtual bool isAlwaysOnTop() const;
    virtual void setAlwaysOnTop(bool alwaysOnTop);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setAlwaysOnTop(T) = delete;

    // 超えると古い行から消える
    // 最初は10000
    [[nodiscard]] virtual int getMaxLines() const;

    // 0以下は警告を出して何もしない
    virtual void setMaxLines(int lines);

    // 行の左に、その行を出した時刻(LoopCtrlのgetMs())を表示するか
    // ウインドウのTimeのボタンでも切り替わる
    // 最初はtrue
    [[nodiscard]] virtual bool isShowTime() const;
    virtual void setShowTime(bool show);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setShowTime(T) = delete;

    // 最初はコンストラクタで決めた値
    [[nodiscard]] virtual bool isShowWarnings() const;

    virtual void setShowWarnings(bool show);
    // 番号などの数がtrueやfalseとして扱われないよう、bool以外を渡すとコンパイルエラーにする
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setShowWarnings(T) = delete;

    // Logのウインドウに入ったキーを、つなぎ先のWindowのKeyboardに渡すか
    // 最初はfalse
    [[nodiscard]] virtual bool isForward() const;

    // falseにすると、渡したキーは離したものとして扱う
    virtual void setForward(bool forward);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setForward(T) = delete;

    // 最初のフォントでは日本語を出せない
    // 相対パスは実行ファイルの隣、パスを書いたcppのフォルダの順に探す
    // 読めなかったときは警告を出して何もしない
    virtual void setFont(AssetPath path);

    // 最初は13で、setTextSize()を呼ばずにsetFont()でフォントを変えると16になる
    [[nodiscard]] virtual double getTextSize() const;

    // setFont()で変えたフォントでは、Fontの大きさと同じく1emのピクセル数
    // 0以下、1000より大きい値、NaN、無限大は、警告を出して何もしない
    virtual void setTextSize(Pixels size);

    // 値を前から順に並べて出す
    // 書き方は<format>の{}と同じ
    //
    // print()、println()、printf()の文字列には、次の並びを書ける
    // \x1b[0m：見た目を全て元に戻す
    // \x1b[1m、\x1b[3m、\x1b[4m、\x1b[9m：太字、斜体、下線、取り消し線
    // \x1b[22m、\x1b[23m、\x1b[24m、\x1b[29m：太字、斜体、下線、取り消し線をそれぞれ戻す
    // \x1b[30mから\x1b[37m：文字を黒、赤、緑、黄、青、紫、水色、白にする
    // \x1b[90mから\x1b[97m：文字を上の8色の明るい版にする
    // \x1b[40mから\x1b[47m、\x1b[100mから\x1b[107m：背景を同じ順の色にする
    // \x1b[38;2;R;G;Bm、\x1b[48;2;R;G;Bm：文字、背景を好きな色にする(R、G、Bは0から255)
    // \x1b[39m、\x1b[49m：文字、背景の色を戻す
    // \x1b[2J：ログを全て消す
    // \x1b[K：そこから行の終わりまでを消す
    // \r：行の頭に戻り、次の文字から上書きする
    //
    // 見た目は次のprint()や次の行にも続くので、終わったら\x1b[0mで戻す
    // mで終わるものは、\x1b[1;31mのように;で区切って1つにまとめられる
    // 他の並びは、警告を出してその並びだけを無視する
    template <Internal::LogValue... Values>
    void print(const Values&... values)
    {
      std::string text;
      (Internal::appendLogValueOf(text, values), ...);
      write(text);
    }

    // print()の後に改行する
    template <Internal::LogValue... Values>
    void println(const Values&... values)
    {
      std::string text;
      (Internal::appendLogValueOf(text, values), ...);
      text += '\n';
      write(text);
    }

    // formatの%から始まる指定を、後ろの値で前から順に置き換えて出す
    // 指定の書き方はCのprintfと同じで、%n、%ls、%lcだけは使えない
    // 最後に改行しないので、改行するときはformatに\nを書く
    // %sにはstd::stringも渡せ、%fなどの小数の指定には整数も渡せる
    // 値の型か数が指定と合わないときは、警告を出して何も出さない
    template <Internal::LogFormattable... Values>
    void printf(std::string_view format, const Values&... values)
    {
      const std::array<Internal::LogFormatValue, sizeof...(Values)> list{ Internal::logFormatValueOf(values)... };
      writeFormat(format, list);
    }

  private:
    friend struct Internal::LogAccess;

    void write(std::string_view text);
    void writeFormat(std::string_view format, std::span<const Internal::LogFormatValue> values);

    std::unique_ptr<Internal::LogState> state_;
  };
}
