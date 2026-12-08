#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Units/Pixels.hpp>

#include <concepts>
#include <cstddef>
#include <memory>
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

  private:
    friend struct Internal::LogAccess;

    void write(std::string_view text);

    std::unique_ptr<Internal::LogState> state_;
  };
}
