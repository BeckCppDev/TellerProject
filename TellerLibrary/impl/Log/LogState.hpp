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

struct ImFont;
struct ImGuiContext;

namespace Teller::Internal {
// px
constexpr int logTimePadding = 4;
constexpr int logTextPaddingX = 6;
constexpr int logTextPaddingY = 8;
constexpr int logScrollbarWidth = 14;
constexpr int logBandHeight = 27;

// 80文字×24行と時刻の表示幅
constexpr int defaultLogWidth =
    logTimePadding + 7 * (16 + 80) + logTextPaddingX * 2 + logScrollbarWidth;
constexpr int defaultLogHeight = logTextPaddingY * 2 + 17 * 24 + logBandHeight;

constexpr int defaultMaxLines = 10000;

constexpr double builtInTextSize = 13.0; // 既定フォントの等倍
constexpr double loadedTextSize = 16.0;  // 漢字のつぶれ防止

// widthとheightは次回のopen()用
struct LogSettings {
  std::string title = "Log";
  int width = defaultLogWidth;
  int height = defaultLogHeight;
  bool resizable = true;
  bool alwaysOnTop = false;
};

// エスケープシーケンスによる装飾
struct LogStyle {
  std::optional<std::uint32_t> textColor;       // 0xRRGGBB(空なら既定)
  std::optional<std::uint32_t> backgroundColor; // 空なら背景なし
  bool bold = false;
  bool italic = false;
  bool underline = false;
  bool strikethrough = false;

  bool operator==(const LogStyle &) const = default;
};

// 同じ見た目の範囲
struct LogStyleRun {
  std::size_t bytes = 0;
  LogStyle style;
};

struct LogLine {
  std::string text;              // エスケープシーケンスを除く
  std::vector<LogStyleRun> runs; // bytesの合計はtextの長さ
  std::uint64_t ms = 0;          // 最初の出力の時刻
  bool hasTime = false;          // 出力なしならfalse
};

struct LogTextPoint {
  std::uint64_t line = 0; // 消えた行を含む通し番号
  std::size_t byte = 0;   // 行頭からのバイト数

  auto operator<=>(const LogTextPoint &) const = default;
};

// 選択の単位
enum class LogSelectUnit {
  character,
  word,
  line,
};

// open()ごとに初期化
struct LogView {
  bool paused = false; // 自動スクロールの停止
  bool selecting = false;
  LogSelectUnit unit = LogSelectUnit::character;

  // 単語か行の選択の起点
  LogTextPoint anchorFirst;
  LogTextPoint anchorLast;

  // 同じなら選択なし(前後の逆転あり)
  LogTextPoint selectionStart;
  LogTextPoint selectionEnd;

  bool atBottom = true;
  float scrollY = 0.0f;

  // 前回の描画時の値
  float lineHeight = 0.0f;
  std::uint64_t addedLines = 0;
  std::uint64_t droppedLines = 0;
};

struct LogState {
  const Window *window = nullptr; // Windowの破棄後はnullptr

  LogSettings settings;
  bool showWarnings = true;
  bool showTime = true;
  bool forward = false;

  // 転送済みで未解放のキー
  std::vector<SDL_Scancode> forwardedKeys;

  // コピーに使用中のC
  std::vector<SDL_Scancode> copyKeys;

  // Dear ImGuiが参照(空なら既定のフォント)
  std::vector<unsigned char> fontBytes;

  double fontHeightRatio = 1.0; // textSizeに対する行の高さ
  double textSize = builtInTextSize;
  bool textSizeChosen = false; // setTextSize()の使用済み

  // 以下droppedLinesまでlogMutex()が必要
  int maxLines = defaultMaxLines;
  std::deque<LogLine> lines{LogLine()}; // 末尾は改行前の行
  std::size_t writeByte = 0;            // 末尾の行の書き込み位置
  LogStyle style;                       // 次の文字の装飾
  std::string escape;                   // 未完のエスケープシーケンス
  std::uint64_t droppedLines = 0;       // 消えた行数

  LogView view;

  // 開いている間のみ有効
  SDL_Window *handle = nullptr;
  SDL_Renderer *renderer = nullptr;
  ImGuiContext *imgui = nullptr;

  ImFont *bandFont = nullptr; // 下部の帯専用

  bool focusClickHeld = false; // 補完したクリックの押下中
  Uint64 lastRenderNs = 0;     // 経過時間の計算用

  bool videoInitialized = false;
};

struct LogAccess {
  [[nodiscard]] static LogState &stateOf(Log &log) { return *log.state_; }
};

// logMutex()が必要
void clearLogLines(LogState &state);

// Logの一覧・行・showWarnings・maxLinesの保護
// 再帰的な警告に対応
[[nodiscard]] std::recursive_mutex &logMutex();
} // namespace Teller::Internal
