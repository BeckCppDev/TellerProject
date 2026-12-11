#pragma once

#include <Teller/Log/Log.hpp>

#include <SDL3/SDL.h>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

// trueにしてライブラリをビルドすると、リリースビルドでもLogが動く
// ライブラリのコンパイルで定義する必要があり、利用者のcppでの#defineは効かない
#ifndef USE_TELLER_LOG_IN_RELEASE
  #define USE_TELLER_LOG_IN_RELEASE false
#endif

// falseのときはDear ImGuiを参照せず、実行ファイルに入れない
#if !defined(NDEBUG) || USE_TELLER_LOG_IN_RELEASE
  #define TELLER_LOG_ENABLED true
#else
  #define TELLER_LOG_ENABLED false
#endif

struct ImFont;
struct ImGuiContext;

namespace Teller::Internal
{
  // 画面の部品の大きさ(px)
  constexpr int logTimePadding = 4;
  constexpr int logTextPaddingX = 6;
  constexpr int logTextPaddingY = 8;
  constexpr int logScrollbarWidth = 14;
  constexpr int logBandHeight = 27;

  // Dear ImGuiの既定のフォント(幅7px、行17px)で、16文字の時刻の列と80文字×24行が入る大きさ
  constexpr int defaultLogWidth = logTimePadding + 7 * (16 + 80) + logTextPaddingX * 2 + logScrollbarWidth;
  constexpr int defaultLogHeight = logTextPaddingY * 2 + 17 * 24 + logBandHeight;

  constexpr int defaultMaxLines = 10000;

  // Dear ImGuiの既定のドット絵のフォントがにじまない大きさ
  constexpr double builtInTextSize = 13.0;

  // 13では漢字がつぶれやすい
  constexpr double loadedTextSize = 16.0;

  // 大きさは次に開くときだけに使う
  struct LogSettings
  {
    std::string title = "Log";
    int width = defaultLogWidth;
    int height = defaultLogHeight;
    bool resizable = true;
    bool alwaysOnTop = false;
  };

  // エスケープシーケンスで変わる文字の見た目
  struct LogStyle
  {
    // 色は0xRRGGBB
    // 空なら既定の色
    std::optional<std::uint32_t> textColor;

    // 空なら塗らない
    std::optional<std::uint32_t> backgroundColor;

    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;

    bool operator==(const LogStyle&) const = default;
  };

  // 同じ見た目が続く範囲
  struct LogStyleRun
  {
    std::size_t bytes = 0;
    LogStyle style;
  };

  struct LogLine
  {
    // エスケープシーケンスは含まない
    std::string text;

    // 行頭から順に並べ、bytesの合計はtextのバイト数と等しい
    std::vector<LogStyleRun> runs;

    // 行に最初の文字が出た時刻
    // 空の行では改行した時刻
    std::uint64_t ms = 0;

    // まだ何も出していない行はfalse
    bool hasTime = false;
  };

  // 古い行が消えても同じ文字を指すよう、lineは消えた行も数えた通し番号
  struct LogTextPoint
  {
    std::uint64_t line = 0;

    // 行頭からのバイト数で、文字の境目を指す
    std::size_t byte = 0;

    auto operator<=>(const LogTextPoint&) const = default;
  };

  // 引っ張ったときに選択を広げる単位
  enum class LogSelectUnit
  {
    character,
    word,
    line,
  };

  // 表示している位置
  // 開くたびに最初の値に戻る
  struct LogView
  {
    // テキストをクリックするか選んでから、他の所をクリックするかコピーするまでtrue
    bool paused = false;

    // 左ボタンで選んでいる間はtrue
    bool selecting = false;

    LogSelectUnit unit = LogSelectUnit::character;

    // ダブルクリックやトリプルクリックで選んだ範囲
    // 引っ張っている間も常に含める
    LogTextPoint anchorFirst;
    LogTextPoint anchorLast;

    // 同じなら何も選んでいない
    // 前後は入れ替わることがある
    LogTextPoint selectionStart;
    LogTextPoint selectionEnd;

    bool atBottom = true;

    float scrollY = 0.0f;

    // 前に描いたときの値
    float lineHeight = 0.0f;
    std::uint64_t addedLines = 0;
    std::uint64_t droppedLines = 0;
  };

  struct LogState
  {
    // Windowが先に消えるとnullptr
    const Window* window = nullptr;

    LogSettings settings;

    bool showWarnings = true;

    bool showTime = true;

    bool forward = false;

    // windowのKeyboardに渡し、まだ離していないキー
    std::vector<SDL_Scancode> forwardedKeys;

    // Ctrl+Cのコピーに使い、まだ離していないC
    // 離したこともwindowのKeyboardに渡さない
    std::vector<SDL_Scancode> copyKeys;

    // 空なら既定のフォントを使う
    // 開いている間はDear ImGuiが参照し続ける
    std::vector<unsigned char> fontBytes;

    // textSizeに対する行の高さの比
    double fontHeightRatio = 1.0;

    double textSize = builtInTextSize;

    // trueならsetFont()でtextSizeを変えない
    bool textSizeChosen = false;

    // logMutex()を取って触る
    int maxLines = defaultMaxLines;

    // 最後の要素は改行前の行
    // logMutex()を取って触る
    std::deque<LogLine> lines{ LogLine() };

    // 最後の行で次の文字を書く位置(行頭からのバイト数)
    // logMutex()を取って触る
    std::size_t writeByte = 0;

    // 次に書く文字の見た目
    // logMutex()を取って触る
    LogStyle style;

    // 読んでいる途中のエスケープシーケンス
    // 複数のprint()に分けて渡されても続きから読む
    // logMutex()を取って触る
    std::string escape;

    // maxLinesを超えて消えた行の数
    // logMutex()を取って触る
    std::uint64_t droppedLines = 0;

    LogView view;

    // 開いている間だけ持つ
    SDL_Window* handle = nullptr;
    SDL_Renderer* renderer = nullptr;
    ImGuiContext* imgui = nullptr;

    // 下部の帯のボタンのフォント
    // setFont()とsetTextSize()では変わらない
    ImFont* bandFont = nullptr;

    // フォーカスを得るクリックを補い、まだ離していないときはtrue
    bool focusClickHeld = false;

    // Dear ImGuiの経過時間にだけ使う
    Uint64 lastRenderNs = 0;

    bool videoInitialized = false;
  };

  // Logの中身をライブラリの内部から読む
  struct LogAccess
  {
    [[nodiscard]] static LogState& stateOf(Log& log)
    {
      return *log.state_;
    }
  };

  // 表示している位置も最初に戻す
  // 呼ぶ側でlogMutex()を取る
  void clearLogLines(LogState& state);

  // 全てのLogのlinesと書く位置、showWarnings、maxLinesと、Logの一覧を守る
  // 警告を写す途中で別の警告が出ても止まらないよう再帰できる
  [[nodiscard]] std::recursive_mutex& logMutex();
}
