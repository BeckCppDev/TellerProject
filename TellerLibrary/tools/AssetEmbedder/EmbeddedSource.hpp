#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Teller::AssetEmbedder {
// EmbedAssets.cmakeの個数と同数
inline constexpr std::size_t shardCount = 16;

struct EmbeddedFile {
  std::string name;                // プロジェクトルート基準
  std::uint64_t id = 0;            // 変数名と振り分けに使用
  std::vector<unsigned char> data; // デバッグビルドでは空
};

std::uint64_t makeAssetId(std::string_view name);

// filesは名前順
std::string makeHeader(const std::vector<EmbeddedFile> &files, bool withData,
                       std::string_view root);

std::string makeShard(const std::vector<EmbeddedFile> &files, std::size_t shard,
                      bool withData);

std::string shardFileName(std::size_t shard);

inline constexpr std::string_view headerFileName = "TellerEmbeddedAssets.hpp";
} // namespace Teller::AssetEmbedder
