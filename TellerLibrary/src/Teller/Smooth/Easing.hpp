#pragma once

namespace Teller {
// 番号でも指定可
enum class Easing {
  linear = 0,     // 等速
  outCubic = 1,   // 終わりが緩やか
  inOutCubic = 2, // 両端が緩やか
  inCubic = 3,    // 始まりが緩やか
  outBack = 4,    // 行き過ぎてから戻る
};
} // namespace Teller
