#pragma once

#include <Teller/Log/Log.hpp>

#include <SDL3/SDL.h>

#include <deque>
#include <mutex>
#include <string>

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

struct ImGuiContext;

namespace Teller::Internal
{
  // Dear ImGuiの既定のフォント(幅7px、行17px)で80文字×24行が入る大きさ
  // 時刻の列16文字、スクロールバー14px、下部の帯27px、余白8pxを含む
  constexpr int defaultLogWidth = 7 * (80 + 16) + 14 + 8 * 2;
  constexpr int defaultLogHeight = 17 * 24 + 27 + 8 * 2;

  constexpr int defaultMaxLines = 10000;

  // 大きさは次に開くときだけに使う
  struct LogSettings
  {
    std::string title = "Log";
    int width = defaultLogWidth;
    int height = defaultLogHeight;
    bool resizable = true;
    bool alwaysOnTop = false;
  };

  struct LogState
  {
    // Windowが先に消えるとnullptr
    const Window* window = nullptr;

    LogSettings settings;

    bool showWarnings = true;

    // logMutex()を取って触る
    int maxLines = defaultMaxLines;

    // 最後の要素は改行前の行
    // logMutex()を取って触る
    std::deque<std::string> lines{ std::string() };

    // 開いている間だけ持つ
    SDL_Window* handle = nullptr;
    SDL_Renderer* renderer = nullptr;
    ImGuiContext* imgui = nullptr;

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

  // 全てのLogのlines、showWarnings、maxLinesと、Logの一覧を守る
  // 警告を写す途中で別の警告が出ても止まらないよう再帰できる
  [[nodiscard]] std::recursive_mutex& logMutex();
}
