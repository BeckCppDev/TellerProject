#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace Teller::AssetEmbedder {
struct FoundLiteral {
  std::string sourceFile;
  std::string value; // 隣接分は連結済み
};

struct ScanResult {
  std::vector<FoundLiteral> literals; // 対応する拡張子のみ
  std::vector<std::string> files;     // includeしたファイルを含む
};

ScanResult scanPreprocessed(std::string_view text);
} // namespace Teller::AssetEmbedder
