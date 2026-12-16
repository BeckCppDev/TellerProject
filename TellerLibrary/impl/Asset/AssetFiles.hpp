#pragma once

#include <Teller/Asset/AssetEmbedding.hpp>

#include <filesystem>
#include <string>
#include <string_view>

struct SDL_IOStream;

namespace Teller::Internal {
std::filesystem::path toPath(std::string_view utf8);
std::string toUtf8(const std::filesystem::path &path);

// 検索順: 実行ファイルの場所 -> ソースの場所
std::string resolveAssetPath(const std::filesystem::path &writtenPath,
                             const std::filesystem::path &sourceDirectory);

// 失敗時はnullptr
// shownPathは警告の表示用
[[nodiscard]] SDL_IOStream *
openAsset(const EmbeddedAsset *embedded,
          const std::filesystem::path &writtenPath,
          const std::filesystem::path &sourceDirectory, std::string &shownPath);

// ファイルごとに1回のみ
// whereは警告のクラス名
void warnLoadFailed(const char *where, const std::string &path,
                    const char *reason);
} // namespace Teller::Internal
