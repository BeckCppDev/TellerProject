#pragma once

namespace Teller
{
  // Textの文字送りがどこまで進んだか
  enum class Progress
  {
    // 始めた瞬間
    started,
    // 途中
    running,
    // 終わった後
    finished,
  };
}
