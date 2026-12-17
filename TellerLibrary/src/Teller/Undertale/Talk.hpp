#pragma once

#include <Teller/Undertale/Speaker.hpp>

#include <cstddef>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace Teller {
// 回の区切り
struct NextTime {
  explicit constexpr NextTime() = default;
};
inline constexpr NextTime nextTime{};

namespace Internal {
struct TalkState;

// 会話の1画面分
struct TalkLine {
  template <std::size_t N>
  TalkLine(const char (&text)[N]) : text(text, N - 1) {} // 終端文字は除外
  TalkLine(std::string text) : text(std::move(text)) {}
  TalkLine(const Speaker &speaker, std::string_view text)
      : speaker(&speaker), text(text) {}
  TalkLine(const Speaker &&,
           std::string_view) = delete; // 一時オブジェクトの防止
  TalkLine(NextTime) : isNextTime(true) {}

  const Speaker *speaker = nullptr; // 話者なしならnullptr
  std::string text;
  bool isNextTime = false;
};
} // namespace Internal

// 開始ごとに次の回へ進行(最後の回は繰り返し)
class Talk {
public:
  Talk(std::initializer_list<Internal::TalkLine> lines);
  virtual ~Talk();

  Talk(const Talk &) = delete;
  Talk &operator=(const Talk &) = delete;
  Talk(Talk &&) = delete;
  Talk &operator=(Talk &&) = delete;

  // 会話の開始(以降の呼び出しは不要)
  // 毎周期の呼び出しでも開始は1回
  virtual void draw();

private:
  std::unique_ptr<Internal::TalkState> state_;
};
} // namespace Teller
