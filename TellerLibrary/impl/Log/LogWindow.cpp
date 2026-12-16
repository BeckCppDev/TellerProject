#include <Log/LogWindow.hpp>

#if TELLER_LOG_ENABLED

#include <Input/InputBus.hpp>
#include <Loop/ClockInternal.hpp>
#include <System/EventPump.hpp>
#include <Window/WindowInternal.hpp>

#include <imgui.h>
#include <imgui_impl_sdlrenderer3.h>

#include <imgui_internal.h> // ImTextCountUtf8BytesFromChar()

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace Teller::Internal {
namespace {
constexpr int logGap = 16;

constexpr double maxLineHeight = 512.0; // IMGUI_FONT_SIZE_MAX

// Dear ImGuiのassert回避
constexpr double maxGlyphHeight = 256.0;

constexpr ImU32 textAreaColor = IM_COL32(16, 17, 20, 255);
constexpr ImU32 timeColumnColor = IM_COL32(30, 33, 41, 255);
constexpr ImU32 bandColor = IM_COL32(48, 53, 66, 255);

constexpr ImU32 selectionColor = IM_COL32(38, 79, 120, 255);

constexpr ImU32 textColor = IM_COL32(230, 230, 230, 255);
constexpr ImU32 timeColor = IM_COL32(130, 140, 160, 255);

constexpr ImU32 buttonColor = IM_COL32(66, 73, 91, 255);
constexpr ImU32 buttonHoveredColor = IM_COL32(84, 93, 116, 255);
constexpr ImU32 buttonActiveColor = IM_COL32(100, 111, 138, 255);

constexpr ImU32 buttonOnColor = IM_COL32(52, 98, 160, 255); // 時刻の表示中

// Releaseでも出力
void logError(const char *what) {
  SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Teller::Log: %s failed: %s", what,
               SDL_GetError());
}

// 接続先の左右に配置
struct Placement {
  int x = SDL_WINDOWPOS_UNDEFINED;
  int y = SDL_WINDOWPOS_UNDEFINED;
};

Placement findPlacement(const LogState &state) {
  const int logWidth = state.settings.width;
  if (state.window == nullptr) {
    return {};
  }
  SDL_Window *game = WindowAccess::stateOf(*state.window).handle;
  if (game == nullptr) {
    return {};
  }

  int gameX = 0;
  int gameY = 0;
  int gameWidth = 0;
  int gameHeight = 0;
  SDL_Rect usable{};
  if (!SDL_GetWindowPosition(game, &gameX, &gameY) ||
      !SDL_GetWindowSize(game, &gameWidth, &gameHeight) ||
      !SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(game), &usable)) {
    return {};
  }

  const int right = gameX + gameWidth + logGap;
  if (right + logWidth <= usable.x + usable.w) {
    return {right, gameY};
  }
  const int left = gameX - logGap - logWidth;
  if (left >= usable.x) {
    return {left, gameY};
  }
  return {};
}

// フォーカスの移動防止
void showWithoutFocus(SDL_Window *window) {
  // 他のウインドウへの影響防止
  const char *current = SDL_GetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
  const std::string previous = current != nullptr ? current : "";
  SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  SDL_ShowWindow(window);
  if (current != nullptr) {
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, previous.c_str());
  } else {
    SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
  }
}

// Dear ImGuiの呼び出し前に必要
void useContext(const LogState &state) {
  ImGui::SetCurrentContext(state.imgui);
}

void forwardKey(LogState &state, const SDL_KeyboardEvent &key) {
  if (!state.forward || state.window == nullptr || key.repeat) {
    return;
  }

  std::erase(state.forwardedKeys, key.scancode);
  if (key.down) {
    state.forwardedKeys.push_back(key.scancode);
  }
  receiveKey(state.window, key.scancode, key.down, true);
}

// フォーカス取得時のクリックの補完
void addFocusClick(LogState &state) {
  float mouseX = 0.0f;
  float mouseY = 0.0f;
  if ((SDL_GetGlobalMouseState(&mouseX, &mouseY) & SDL_BUTTON_LMASK) == 0) {
    return;
  }

  int windowX = 0;
  int windowY = 0;
  int width = 0;
  int height = 0;
  SDL_GetWindowPosition(state.handle, &windowX, &windowY);
  SDL_GetWindowSize(state.handle, &width, &height);
  const float x = mouseX - static_cast<float>(windowX);
  const float y = mouseY - static_cast<float>(windowY);

  // 枠を除外
  if (x < 0.0f || y < 0.0f || x >= static_cast<float>(width) ||
      y >= static_cast<float>(height)) {
    return;
  }
  ImGuiIO &io = ImGui::GetIO();
  io.AddMousePosEvent(x, y);
  io.AddMouseButtonEvent(0, true);
  state.focusClickHeld = true;
}

// 補完したクリックの解放
void releaseFocusClick(LogState &state) {
  if (state.focusClickHeld &&
      (SDL_GetGlobalMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) == 0) {
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    state.focusClickHeld = false;
  }
}

// 下端の制限はBeginChild()
void updateScroll(LogState &state, float lineHeight, float areaHeight) {
  LogView &view = state.view;
  const std::uint64_t addedLines = state.droppedLines + state.lines.size();
  const float wheel = ImGui::GetIO().MouseWheel;

  if (view.atBottom && !view.paused && wheel == 0.0f) {
    // 最下部の表示の維持
    view.scrollY = static_cast<float>(state.lines.size()) * lineHeight;
  } else {
    // 上端の行の維持
    if (view.lineHeight > 0.0f) {
      view.scrollY *= lineHeight / view.lineHeight;
    }

    if (!view.paused) {
      view.scrollY +=
          static_cast<float>(addedLines - view.addedLines) * lineHeight;
    }

    // 消えた行の補正
    view.scrollY -=
        static_cast<float>(state.droppedLines - view.droppedLines) * lineHeight;

    // Dear ImGuiと同じ移動量
    view.scrollY -= wheel * std::min(lineHeight * 5.0f, areaHeight * 0.67f);
    view.scrollY = std::max(view.scrollY, 0.0f);
  }

  view.lineHeight = lineHeight;
  view.addedLines = addedLines;
  view.droppedLines = state.droppedLines;
}

// 空白部分は対象外
bool isMouseOnText(const LogState &state, ImVec2 origin, float lineHeight) {
  // スクロールバーを除外
  const ImDrawList *drawList = ImGui::GetWindowDrawList();
  if (!ImGui::IsMouseHoveringRect(drawList->GetClipRectMin(),
                                  drawList->GetClipRectMax())) {
    return false;
  }

  const ImVec2 mouse = ImGui::GetMousePos();
  const float row = std::floor((mouse.y - origin.y) / lineHeight);
  if (row < 0.0f || row >= static_cast<float>(state.lines.size())) {
    return false;
  }
  const std::string &text = state.lines[static_cast<std::size_t>(row)].text;
  const float width =
      ImGui::CalcTextSize(text.data(), text.data() + text.size()).x;
  return mouse.x >= origin.x && mouse.x < origin.x + width;
}

// ImGui::CalcTextSize()の切り上げ回避
float measureRange(const char *begin, const char *end) {
  return ImGui::GetFont()
      ->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0.0f, begin, end)
      .x;
}

float measureText(const std::string &text, std::size_t bytes) {
  return measureRange(text.data(), text.data() + std::min(bytes, text.size()));
}

// 最も近い文字の境界
LogTextPoint findTextPoint(const LogState &state, ImVec2 origin,
                           float lineHeight) {
  const ImVec2 mouse = ImGui::GetMousePos();
  const std::size_t lastIndex = state.lines.size() - 1;
  const float row = std::floor((mouse.y - origin.y) / lineHeight);
  if (row < 0.0f) {
    return {.line = state.droppedLines, .byte = 0};
  }
  if (row > static_cast<float>(lastIndex)) {
    return {.line = state.droppedLines + lastIndex,
            .byte = state.lines[lastIndex].text.size()};
  }

  const auto index = static_cast<std::size_t>(row);
  const std::string &text = state.lines[index].text;
  const float x = mouse.x - origin.x;
  if (x <= 0.0f) {
    return {.line = state.droppedLines + index, .byte = 0};
  }

  const char *begin = text.data();
  const char *end = begin + text.size();
  const char *hit = end; // マウス位置の文字
  ImFont *font = ImGui::GetFont();
  const float size = ImGui::GetFontSize();
  const float before = font->CalcTextSizeA(size, x, 0.0f, begin, end, &hit).x;
  if (hit < end) {
    const char *next = hit + ImTextCountUtf8BytesFromChar(hit, end);
    const float width = font->CalcTextSizeA(size, FLT_MAX, 0.0f, hit, next).x;
    if (x - before > width / 2.0f) {
      hit = next;
    }
  }
  return {.line = state.droppedLines + index,
          .byte = static_cast<std::size_t>(hit - begin)};
}

// マウス位置の文字の先頭
LogTextPoint findCharPoint(const LogState &state, ImVec2 origin,
                           float lineHeight) {
  const ImVec2 mouse = ImGui::GetMousePos();
  const std::size_t lastIndex = state.lines.size() - 1;
  const float row = std::floor((mouse.y - origin.y) / lineHeight);
  if (row < 0.0f) {
    return {.line = state.droppedLines, .byte = 0};
  }
  if (row > static_cast<float>(lastIndex)) {
    return {.line = state.droppedLines + lastIndex,
            .byte = state.lines[lastIndex].text.size()};
  }

  const auto index = static_cast<std::size_t>(row);
  const std::string &text = state.lines[index].text;
  const float x = mouse.x - origin.x;
  if (x <= 0.0f) {
    return {.line = state.droppedLines + index, .byte = 0};
  }

  const char *begin = text.data();
  const char *end = begin + text.size();
  const char *hit = end;
  ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), x, 0.0f, begin, end,
                                  &hit);
  return {.line = state.droppedLines + index,
          .byte = static_cast<std::size_t>(hit - begin)};
}

struct SelectionRange {
  LogTextPoint first;
  LogTextPoint last;
};

// 消えた行を除外
std::optional<SelectionRange> findSelection(const LogState &state) {
  const LogView &view = state.view;
  if (view.selectionStart == view.selectionEnd) {
    return std::nullopt;
  }
  SelectionRange range{
      .first = std::min(view.selectionStart, view.selectionEnd),
      .last = std::max(view.selectionStart, view.selectionEnd)};

  const LogTextPoint oldest{.line = state.droppedLines, .byte = 0};
  const LogTextPoint newest{.line = state.droppedLines + state.lines.size() - 1,
                            .byte = state.lines.back().text.size()};
  range.first = std::max(range.first, oldest);
  range.last = std::min(range.last, newest);
  if (range.first >= range.last) {
    return std::nullopt;
  }
  return range;
}

struct LinePart {
  std::size_t from = 0;
  std::size_t to = 0;
  bool newline = false; // 行末の改行を含む
};

// \rの上書き対策
std::size_t alignToChar(const std::string &text, std::size_t byte) {
  std::size_t aligned = std::min(byte, text.size());
  // UTF-8の先頭バイトの検索
  while (aligned > 0 && aligned < text.size() &&
         (static_cast<unsigned char>(text[aligned]) & 0xC0) == 0x80) {
    --aligned;
  }
  return aligned;
}

std::optional<LinePart> findLinePart(const LogState &state,
                                     const SelectionRange &range,
                                     std::size_t index) {
  const std::uint64_t line = state.droppedLines + index;
  if (line < range.first.line || line > range.last.line) {
    return std::nullopt;
  }
  const std::string &text = state.lines[index].text;
  return LinePart{
      .from =
          line == range.first.line ? alignToChar(text, range.first.byte) : 0,
      .to = line == range.last.line ? alignToChar(text, range.last.byte)
                                    : text.size(),
      .newline = line != range.last.line,
  };
}

// マウスが選択範囲上ならtrue
bool drawSelection(const LogState &state, const SelectionRange &range,
                   std::size_t index, ImVec2 position, float lineHeight) {
  const std::optional<LinePart> part = findLinePart(state, range, index);
  if (!part) {
    return false;
  }
  const std::string &text = state.lines[index].text;
  const float left = position.x + measureText(text, part->from);
  float right = position.x + measureText(text, part->to);

  if (part->newline) {
    right += measureText(" ", 1); // 改行は空白1つ分
  }
  if (right <= left) {
    return false;
  }

  const ImVec2 min(left, position.y);
  const ImVec2 max(right, position.y + lineHeight);
  ImGui::GetWindowDrawList()->AddRectFilled(min, max, selectionColor);
  return ImGui::IsMouseHoveringRect(min, max);
}

ImU32 toImColor(std::uint32_t rgb) {
  return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255);
}

void drawBackgrounds(const LogLine &line, ImVec2 position, float lineHeight) {
  const char *begin = line.text.data();
  float left = position.x;
  for (const LogStyleRun &run : line.runs) {
    const char *end = begin + run.bytes;
    const float right = left + measureRange(begin, end);
    if (run.style.backgroundColor) {
      ImGui::GetWindowDrawList()->AddRectFilled(
          ImVec2(left, position.y), ImVec2(right, position.y + lineHeight),
          toImColor(*run.style.backgroundColor));
    }
    begin = end;
    left = right;
  }
}

void drawLineText(const LogLine &line, ImVec2 position, double textSize) {
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  const auto size = static_cast<float>(textSize);

  const float baseline = std::floor(position.y + ImGui::GetFontBaked()->Ascent);
  const float lineThickness = std::max(1.0f, std::round(size / 14.0f));

  const char *begin = line.text.data();
  float left = position.x;
  for (const LogStyleRun &run : line.runs) {
    const LogStyle &style = run.style;
    const char *end = begin + run.bytes;
    const float right = left + measureRange(begin, end);
    const ImU32 color =
        style.textColor ? toImColor(*style.textColor) : textColor;
    const int firstVertex = drawList->VtxBuffer.Size;

    // Teller::Fontと同じ太さ
    const float boldWidth =
        style.bold ? std::max(1.0f, std::floor(size / 10.0f)) : 0.0f;
    const float boldStep = std::max(1.0f, std::ceil(boldWidth / 2.0f));
    for (float shift = 0.0f; shift < boldWidth; shift += boldStep) {
      drawList->AddText(ImVec2(left + shift, position.y), color, begin, end);
    }
    drawList->AddText(ImVec2(left + boldWidth, position.y), color, begin, end);

    // 頂点の移動による斜体
    if (style.italic) {
      constexpr float slant = 0.21f; // Teller::Fontに近い傾き
      for (int i = firstVertex; i < drawList->VtxBuffer.Size; ++i) {
        ImVec2 &vertex = drawList->VtxBuffer[i].pos;
        vertex.x += (baseline - vertex.y) * slant;
      }
    }

    if (style.underline) {
      const float top = baseline + lineThickness;
      drawList->AddRectFilled(ImVec2(left, top),
                              ImVec2(right, top + lineThickness), color);
    }
    if (style.strikethrough) {
      const float top = std::floor(baseline - size * 0.3f);
      drawList->AddRectFilled(ImVec2(left, top),
                              ImVec2(right, top + lineThickness), color);
    }
    begin = end;
    left = right;
  }
}

void copySelection(LogState &state, const SelectionRange &range) {
  std::string copied;
  for (std::size_t index =
           static_cast<std::size_t>(range.first.line - state.droppedLines);
       index < state.lines.size(); ++index) {
    const std::optional<LinePart> part = findLinePart(state, range, index);
    if (!part) {
      break;
    }
    copied.append(state.lines[index].text, part->from, part->to - part->from);
    if (part->newline) {
      copied += '\n'; // Windowsの\r\n変換はSDL3
    }
  }

  if (!SDL_SetClipboardText(copied.c_str())) {
    logError("SDL_SetClipboardText");
    return;
  }
  state.view.selectionEnd = state.view.selectionStart;
  state.view.paused = false;
}

// ダブルクリックの選択単位
enum class CharKind {
  word, // 英数字・_・ASCII以外
  space,
  symbol, // 1文字単位
};

// UTF-8は1バイトで判定可
CharKind kindOf(char c) {
  const auto byte = static_cast<unsigned char>(c);
  const bool letter =
      (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
  const bool digit = byte >= '0' && byte <= '9';
  if (letter || digit || byte == '_' || byte >= 0x80) {
    return CharKind::word;
  }
  if (byte == ' ' || byte == '\t') {
    return CharKind::space;
  }
  return CharKind::symbol;
}

// 行末の単語は空の範囲
SelectionRange findUnitAround(const LogState &state, LogTextPoint point,
                              LogSelectUnit unit) {
  const std::string &text =
      state.lines[static_cast<std::size_t>(point.line - state.droppedLines)]
          .text;
  if (unit == LogSelectUnit::line) {
    return {.first = {.line = point.line, .byte = 0},
            .last = {.line = point.line, .byte = text.size()}};
  }
  if (point.byte >= text.size()) {
    return {.first = point, .last = point};
  }

  std::size_t from = point.byte;
  std::size_t to = from + static_cast<std::size_t>(ImTextCountUtf8BytesFromChar(
                              text.data() + from, text.data() + text.size()));
  const CharKind kind = kindOf(text[from]);
  if (kind != CharKind::symbol) {
    while (from > 0 && kindOf(text[from - 1]) == kind) {
      --from;
    }
    while (to < text.size() && kindOf(text[to]) == kind) {
      ++to;
    }
  }
  return {.first = {.line = point.line, .byte = from},
          .last = {.line = point.line, .byte = to}};
}

// コピーに使用したCならtrue
bool handleCopyKey(LogState &state, const SDL_KeyboardEvent &key) {
  if (!key.down) {
    return std::erase(state.copyKeys, key.scancode) > 0;
  }
  if (key.repeat || key.key != SDLK_C || (key.mod & SDL_KMOD_CTRL) == 0) {
    return false;
  }

  const std::lock_guard lock(logMutex());
  const std::optional<SelectionRange> selection = findSelection(state);
  if (!selection) {
    return false;
  }
  copySelection(state, *selection);
  state.copyKeys.push_back(key.scancode);
  return true;
}

// クリック回数で文字・単語・行を選択
// BeginChild()内に限る
void updateSelection(LogState &state, ImVec2 origin, float lineHeight) {
  LogView &view = state.view;
  const ImDrawList *drawList = ImGui::GetWindowDrawList();
  const ImVec2 areaMin = drawList->GetClipRectMin();
  const ImVec2 areaMax = drawList->GetClipRectMax();

  if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    // スクロールバーは対象外
    view.selecting = ImGui::IsMouseHoveringRect(areaMin, areaMax);
    view.unit = LogSelectUnit::character;
    view.selectionStart = view.selecting
                              ? findTextPoint(state, origin, lineHeight)
                              : LogTextPoint();
    view.selectionEnd = view.selectionStart;

    const int clicks = ImGui::GetMouseClickedCount(ImGuiMouseButton_Left);
    if (view.selecting && clicks >= 2) {
      // 単語: 文字上のみ / 行: 行上のみ
      const float row =
          std::floor((ImGui::GetMousePos().y - origin.y) / lineHeight);
      const bool onLine =
          row >= 0.0f && row < static_cast<float>(state.lines.size());
      view.unit = clicks == 2 ? LogSelectUnit::word : LogSelectUnit::line;
      view.selecting = view.unit == LogSelectUnit::word
                           ? isMouseOnText(state, origin, lineHeight)
                           : onLine;
      if (view.selecting) {
        const SelectionRange anchor = findUnitAround(
            state, findCharPoint(state, origin, lineHeight), view.unit);
        view.anchorFirst = anchor.first;
        view.anchorLast = anchor.last;
        view.selectionStart = anchor.first;
        view.selectionEnd = anchor.last;
        view.paused = true;
      } else {
        view.unit = LogSelectUnit::character;
      }
    }
  }

  if (!view.selecting) {
    return;
  }
  if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    view.selecting = false;
    view.unit = LogSelectUnit::character;
    return;
  }

  if (!ImGui::IsMousePosValid()) { // ウインドウの外
    return;
  }
  if (view.unit == LogSelectUnit::character) {
    view.selectionEnd = findTextPoint(state, origin, lineHeight);
  } else {
    // 逆方向のドラッグ時の起点
    const SelectionRange around = findUnitAround(
        state, findCharPoint(state, origin, lineHeight), view.unit);
    if (around.first < view.anchorFirst) {
      view.selectionStart = view.anchorLast;
      view.selectionEnd = around.first;
    } else {
      view.selectionStart = view.anchorFirst;
      view.selectionEnd = std::max(around.last, view.anchorLast);
    }
  }

  if (view.selectionStart != view.selectionEnd) {
    view.paused = true;
  }

  // 範囲外へのドラッグで自動スクロール
  // 縦の反映はupdateScroll()
  const ImVec2 mouse = ImGui::GetMousePos();
  if (mouse.y < areaMin.y) {
    view.scrollY = std::max(0.0f, view.scrollY - lineHeight);
  } else if (mouse.y >= areaMax.y) {
    view.scrollY = std::min(ImGui::GetScrollMaxY(), view.scrollY + lineHeight);
  }
  if (mouse.x < areaMin.x) {
    ImGui::SetScrollX(std::max(0.0f, ImGui::GetScrollX() - lineHeight));
  } else if (mouse.x >= areaMax.x) {
    ImGui::SetScrollX(
        std::min(ImGui::GetScrollMaxX(), ImGui::GetScrollX() + lineHeight));
  }
}

// 時刻の列の位置合わせ用
struct VisibleLines {
  float originY = 0.0f; // 先頭の行の上端
  float lineHeight = 0.0f;
  float bottom = 0.0f; // スクロールバーを除く下端
};

VisibleLines drawTextArea(LogState &state, ImVec2 position, ImVec2 size) {
  const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
  updateScroll(state, lineHeight, size.y);

  ImGui::SetCursorPos(position);
  // 横の0: 自動 / -1: 変更なし
  ImGui::SetNextWindowContentSize(
      ImVec2(0.0f, static_cast<float>(state.lines.size()) * lineHeight));
  ImGui::SetNextWindowScroll(ImVec2(-1.0f, state.view.scrollY));

  // ホイールはupdateScroll()
  constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_HorizontalScrollbar |
                                     ImGuiWindowFlags_AlwaysVerticalScrollbar |
                                     ImGuiWindowFlags_NoScrollWithMouse;
  ImGui::BeginChild("Text", size, ImGuiChildFlags_AlwaysUseWindowPadding,
                    flags);

  const float wheelX = ImGui::GetIO().MouseWheelH;
  if (wheelX != 0.0f) {
    ImGui::SetScrollX(
        std::max(0.0f, ImGui::GetScrollX() - wheelX * lineHeight * 2.0f));
  }

  // スクロールバーの操作の反映
  state.view.scrollY = ImGui::GetScrollY();
  state.view.atBottom = state.view.scrollY >= ImGui::GetScrollMaxY();

  const ImVec2 origin = ImGui::GetCursorScreenPos();

  if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    state.view.paused = isMouseOnText(state, origin, lineHeight);
  }
  updateSelection(state, origin, lineHeight);

  const std::optional<SelectionRange> selection = findSelection(state);
  bool copyRequested = false; // 選択範囲の右クリック

  ImGuiListClipper clipper;
  clipper.Begin(static_cast<int>(state.lines.size()), lineHeight);
  while (clipper.Step()) {
    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
      const auto index = static_cast<std::size_t>(i);

      const LogLine &line = state.lines[index];
      const ImVec2 linePosition = ImGui::GetCursorScreenPos();

      // 背景 -> 選択 -> 文字
      drawBackgrounds(line, linePosition, lineHeight);
      if (selection &&
          drawSelection(state, *selection, index, linePosition, lineHeight) &&
          ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        copyRequested = true;
      }
      drawLineText(line, linePosition, state.textSize);

      // 横スクロールの範囲の確保
      ImGui::Dummy(ImGui::CalcTextSize(line.text.data(),
                                       line.text.data() + line.text.size()));
    }
  }
  clipper.End();

  if (copyRequested) {
    copySelection(state, *selection);
  }

  const VisibleLines visible{
      .originY = origin.y,
      .lineHeight = lineHeight,
      .bottom = ImGui::GetWindowDrawList()->GetClipRectMax().y};
  ImGui::EndChild();
  return visible;
}

// 列の揺れ防止
float measureTimeColumn() {
  std::string text = formatLogTime(currentLogMs());
  std::replace_if(
      text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; },
      '0');
  return std::ceil(ImGui::CalcTextSize(text.c_str()).x) +
         static_cast<float>(logTimePadding);
}

void drawTimeColumn(const LogState &state, const VisibleLines &visible,
                    ImVec2 size) {
  ImDrawList *drawList = ImGui::GetWindowDrawList();
  drawList->AddRectFilled(ImVec2(0.0f, 0.0f), size, timeColumnColor);
  drawList->PushClipRect(ImVec2(0.0f, 0.0f), ImVec2(size.x, visible.bottom),
                         true);

  // 表示範囲のみ描画
  const auto first = static_cast<std::size_t>(
      std::max(0.0f, std::floor(-visible.originY / visible.lineHeight)));
  for (std::size_t i = first; i < state.lines.size(); ++i) {
    const float y =
        visible.originY + static_cast<float>(i) * visible.lineHeight;
    if (y >= visible.bottom) {
      break;
    }
    if (state.lines[i].hasTime) {
      drawList->AddText(ImVec2(static_cast<float>(logTimePadding), y),
                        timeColor, formatLogTime(state.lines[i].ms).c_str());
    }
  }
  drawList->PopClipRect();
}

void drawBand(LogState &state, float top) {
  const ImVec2 display = ImGui::GetIO().DisplaySize;
  ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(0.0f, top), display,
                                            bandColor);

  // bandFontは日本語非対応
  constexpr const char *timeLabel = "Time";
  constexpr const char *clearLabel = "Clear";
  constexpr const char *bottomLabel = "Bottom";

  ImGui::PushFont(state.bandFont, static_cast<float>(builtInTextSize));
  const ImGuiStyle &style = ImGui::GetStyle();
  const float gap = style.ItemSpacing.y;
  const float labels = ImGui::CalcTextSize(timeLabel).x +
                       ImGui::CalcTextSize(clearLabel).x +
                       ImGui::CalcTextSize(bottomLabel).x;
  const float width = labels + style.FramePadding.x * 6.0f + gap * 2.0f;
  const float y =
      top +
      (static_cast<float>(logBandHeight) - ImGui::GetFrameHeight()) / 2.0f;
  ImGui::SetCursorPos(ImVec2(std::max(gap, display.x - gap - width), y));

  ImGui::PushStyleColor(ImGuiCol_Button,
                        state.showTime ? buttonOnColor : buttonColor);
  const bool timePressed = ImGui::Button(timeLabel);
  ImGui::PopStyleColor();
  if (timePressed) {
    state.showTime = !state.showTime;
  }

  ImGui::SameLine(0.0f, gap);
  if (ImGui::Button(clearLabel)) {
    clearLogLines(state);
  }

  ImGui::SameLine(0.0f, gap);
  if (ImGui::Button(bottomLabel)) {
    state.view.paused = false;
    state.view.atBottom = true; // 反映は次のupdateScroll()
  }
  ImGui::PopFont();
}

void applyStyle() {
  ImGui::StyleColorsDark();
  ImGuiStyle &style = ImGui::GetStyle();
  style.WindowPadding = ImVec2(static_cast<float>(logTextPaddingX),
                               static_cast<float>(logTextPaddingY));
  style.WindowBorderSize = 0.0f;
  style.ScrollbarSize = static_cast<float>(logScrollbarWidth);
  style.Colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(textColor);
  style.Colors[ImGuiCol_ChildBg] =
      ImGui::ColorConvertU32ToFloat4(textAreaColor);
  style.Colors[ImGuiCol_Button] = ImGui::ColorConvertU32ToFloat4(buttonColor);
  style.Colors[ImGuiCol_ButtonHovered] =
      ImGui::ColorConvertU32ToFloat4(buttonHoveredColor);
  style.Colors[ImGuiCol_ButtonActive] =
      ImGui::ColorConvertU32ToFloat4(buttonActiveColor);
}
} // namespace

std::uint64_t currentLogMs() {
  return clockFrames() * 1000 / static_cast<std::uint64_t>(clockFps());
}

std::string formatLogTime(std::uint64_t ms) {
  const std::uint64_t seconds = ms / 1000;
  return std::format("{:02}:{:02}:{:02}.{:03} -> ", seconds / 3600,
                     seconds / 60 % 60, seconds % 60, ms % 1000);
}

bool openLogWindow(LogState &state) {
  // Windowとは独立
  if (!state.videoInitialized) {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
      logError("SDL_InitSubSystem");
      return false;
    }
    state.videoInitialized = true;
  }

  const Placement placement = findPlacement(state);

  const SDL_PropertiesID props = SDL_CreateProperties();
  const LogSettings &settings = state.settings;
  SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING,
                        settings.title.c_str());
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER,
                        settings.width);
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER,
                        settings.height);
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, placement.x);
  SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, placement.y);
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN,
                         settings.resizable);
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_ALWAYS_ON_TOP_BOOLEAN,
                         settings.alwaysOnTop);
  // 設定途中の表示防止
  SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, true);
  state.handle = SDL_CreateWindowWithProperties(props);
  SDL_DestroyProperties(props);
  if (state.handle == nullptr) {
    logError("SDL_CreateWindowWithProperties");
    return false;
  }

  state.renderer = SDL_CreateRenderer(state.handle, nullptr);
  if (state.renderer == nullptr) {
    logError("SDL_CreateRenderer");
    closeLogWindow(state);
    return false;
  }

  ImGuiContext *previous = ImGui::GetCurrentContext();
  state.imgui = ImGui::CreateContext();
  useContext(state);
  ImGuiIO &io = ImGui::GetIO();

  // 設定ファイルの出力防止
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;

  applyStyle();
  const bool rendererReady = ImGui_ImplSDLRenderer3_Init(state.renderer);
  ImGui::SetCurrentContext(previous);
  if (!rendererReady) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "Teller::Log: ImGui_ImplSDLRenderer3_Init failed");
    closeLogWindow(state);
    return false;
  }
  applyLogFont(state);
  state.view = LogView();

  state.lastRenderNs = SDL_GetTicksNS();
  showWithoutFocus(state.handle);
  return true;
}

void closeLogWindow(LogState &state) {
  if (state.handle != nullptr) {
    cancelHold(state.handle);
  }

  releaseForwardedKeys(state); // 閉じる前に限る
  state.copyKeys.clear();

  if (state.imgui != nullptr) {
    ImGuiContext *previous = ImGui::GetCurrentContext();
    useContext(state);
    if (ImGui::GetIO().BackendRendererUserData != nullptr) {
      ImGui_ImplSDLRenderer3_Shutdown();
    }
    ImGui::DestroyContext(state.imgui);
    ImGui::SetCurrentContext(previous == state.imgui ? nullptr : previous);
    state.imgui = nullptr;
    state.bandFont = nullptr;
    state.focusClickHeld = false;
  }
  if (state.renderer != nullptr) {
    SDL_DestroyRenderer(state.renderer);
    state.renderer = nullptr;
  }
  if (state.handle != nullptr) {
    SDL_DestroyWindow(state.handle);
    state.handle = nullptr;
  }
}

void applyLogFont(LogState &state) {
  if (state.imgui == nullptr) {
    return;
  }
  ImGuiContext *previous = ImGui::GetCurrentContext();
  useContext(state);
  ImFontAtlas &fonts = *ImGui::GetIO().Fonts;
  ImFont *oldFont = ImGui::GetIO().FontDefault;

  if (state.bandFont == nullptr) {
    ImFontConfig bandConfig;
    bandConfig.SizePixels = static_cast<float>(builtInTextSize);
    state.bandFont = fonts.AddFontDefaultBitmap(&bandConfig);
  }

  // 行の高さの切り上げの補正
  const double exactHeight = state.textSize * state.fontHeightRatio;
  const double lineHeight = std::min(std::ceil(exactHeight), maxLineHeight);
  ImFontConfig config;
  config.SizePixels = static_cast<float>(lineHeight);
  config.ExtraSizeScale = static_cast<float>(exactHeight / lineHeight);
  config.RasterizerDensity =
      static_cast<float>(std::min(1.0, maxGlyphHeight / exactHeight));

  ImFont *newFont = nullptr;
  if (!state.fontBytes.empty()) {
    config.FontDataOwnedByAtlas = false;
    newFont = fonts.AddFontFromMemoryTTF(
        state.fontBytes.data(), static_cast<int>(state.fontBytes.size()),
        config.SizePixels, &config);
  } else {
    config.PixelSnapH = true;
    if (state.textSize == builtInTextSize) { // 13以外はにじみあり
      newFont = fonts.AddFontDefaultBitmap(&config);
    } else {
      newFont = fonts.AddFontDefaultVector(&config);
    }
  }

  ImGui::GetIO().FontDefault = newFont;
  if (oldFont != nullptr) {
    fonts.RemoveFont(oldFont);
  }
  ImGui::GetStyle().FontSizeBase = config.SizePixels;
  ImGui::SetCurrentContext(previous);
}

void releaseForwardedKeys(LogState &state) {
  if (state.window != nullptr) {
    for (const SDL_Scancode scancode : state.forwardedKeys) {
      receiveKey(state.window, scancode, false, true);
    }
  }
  state.forwardedKeys.clear();
}

void handleLogWindowEvent(LogState &state, const SDL_Event &event) {
  if (state.imgui == nullptr) {
    return;
  }
  useContext(state);
  ImGuiIO &io = ImGui::GetIO();
  switch (event.type) {
  case SDL_EVENT_MOUSE_MOTION: {
    io.AddMousePosEvent(event.motion.x, event.motion.y);
    break;
  }
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP: {
    int button = -1;
    switch (event.button.button) {
    case SDL_BUTTON_LEFT: {
      button = 0;
      break;
    }
    case SDL_BUTTON_RIGHT: {
      button = 1;
      break;
    }
    case SDL_BUTTON_MIDDLE: {
      button = 2;
      break;
    }
    default: {
      break;
    }
    }
    if (button >= 0) {
      io.AddMouseButtonEvent(button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
    }
    break;
  }
  case SDL_EVENT_MOUSE_WHEEL: {
    io.AddMouseWheelEvent(-event.wheel.x, event.wheel.y); // 横はSDL3と逆
    break;
  }
  case SDL_EVENT_WINDOW_MOUSE_LEAVE: {
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); // ウインドウの外
    break;
  }
  case SDL_EVENT_WINDOW_FOCUS_GAINED:
  case SDL_EVENT_WINDOW_FOCUS_LOST: {
    io.AddFocusEvent(event.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
    if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
      addFocusClick(state);
    } else {
      state.view.paused = false;   // 別のウインドウへのクリック扱い
      releaseForwardedKeys(state); // 解放の通知の漏れ対策
      state.copyKeys.clear();
    }
    break;
  }
  case SDL_EVENT_KEY_DOWN:
  case SDL_EVENT_KEY_UP: {
    if (!handleCopyKey(state, event.key)) {
      forwardKey(state, event.key);
    }
    break;
  }
  default: {
    break;
  }
  }
}

void renderLogWindow(LogState &state) {
  if (state.imgui == nullptr) {
    return;
  }
  useContext(state);
  ImGuiIO &io = ImGui::GetIO();

  // 高DPI対応
  int width = 0;
  int height = 0;
  int pixelWidth = 0;
  int pixelHeight = 0;
  SDL_GetWindowSize(state.handle, &width, &height);
  SDL_GetWindowSizeInPixels(state.handle, &pixelWidth, &pixelHeight);
  if ((SDL_GetWindowFlags(state.handle) & SDL_WINDOW_MINIMIZED) != 0 ||
      width <= 0 || height <= 0) {
    state.lastRenderNs = SDL_GetTicksNS();
    return;
  }
  io.DisplaySize =
      ImVec2(static_cast<float>(width), static_cast<float>(height));
  io.DisplayFramebufferScale =
      ImVec2(static_cast<float>(pixelWidth) / static_cast<float>(width),
             static_cast<float>(pixelHeight) / static_cast<float>(height));

  const Uint64 now = SDL_GetTicksNS();
  const double elapsed = static_cast<double>(now - state.lastRenderNs) /
                         static_cast<double>(SDL_NS_PER_SECOND);
  io.DeltaTime = elapsed > 0.0 ? static_cast<float>(elapsed) : 1.0f / 1000.0f;
  state.lastRenderNs = now;

  releaseFocusClick(state);
  ImGui_ImplSDLRenderer3_NewFrame();
  ImGui::NewFrame();

  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(io.DisplaySize);
  constexpr ImGuiWindowFlags flags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
      ImGuiWindowFlags_NoBringToFrontOnFocus;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::Begin("Log", nullptr, flags);
  ImGui::PopStyleVar();

  const float bandTop =
      std::max(1.0f, io.DisplaySize.y - static_cast<float>(logBandHeight));
  const float timeWidth = state.showTime ? measureTimeColumn() : 0.0f;
  const VisibleLines visible = drawTextArea(
      state, ImVec2(timeWidth, 0.0f),
      ImVec2(std::max(1.0f, io.DisplaySize.x - timeWidth), bandTop));
  if (state.showTime) {
    drawTimeColumn(state, visible, ImVec2(timeWidth, bandTop));
  }
  drawBand(state, bandTop);
  ImGui::End();

  ImGui::Render();
  SDL_SetRenderDrawColor(state.renderer, 0, 0, 0, 255);
  SDL_RenderClear(state.renderer);
  ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), state.renderer);
  SDL_RenderPresent(state.renderer);
}
} // namespace Teller::Internal

#endif
