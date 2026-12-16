#pragma once

#include <Teller/Asset/AssetEmbedding.hpp>

#include <cstddef>
#include <source_location>
#include <string_view>
#include <utility>
#include <vector>

// TELLER_ASSET_SCANはアセット走査用
#if !defined(TELLER_ASSET_SCAN) && __has_include(<TellerEmbeddedAssets.hpp>)
#include <TellerEmbeddedAssets.hpp>
#define TELLER_HAS_EMBEDDED_ASSETS 1
#else
#define TELLER_HAS_EMBEDDED_ASSETS 0
#endif

namespace Teller::Internal {
// コンパイルエラーの表示用
// 非対応の拡張子も対象
inline void assetFileNotFoundInsideProjectFolder() {}

// 未生成時とデバッグビルドはnullptr
consteval const EmbeddedAsset *
findEmbeddedAsset([[maybe_unused]] std::string_view path,
                  [[maybe_unused]] std::string_view sourceFile) {
#if TELLER_HAS_EMBEDDED_ASSETS
  char name[assetNameCapacity]{};
  std::size_t length = 0;
  if (makeAssetName(EmbeddedAssets::root, sourceFile, path, name, length) !=
      AssetNameResult::ok) {
    assetFileNotFoundInsideProjectFolder();
  }

  const std::string_view key(name, length);

  // 二分探索
  std::size_t low = 0;
  std::size_t high = EmbeddedAssets::names.size();
  while (low < high) {
    const std::size_t middle = low + (high - low) / 2;
    if (EmbeddedAssets::names[middle] < key) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  if (low == EmbeddedAssets::names.size() ||
      EmbeddedAssets::names[low] != key) {
    assetFileNotFoundInsideProjectFolder();
  }
  return EmbeddedAssets::assetAt(low);
#else
  return nullptr;
#endif
}
} // namespace Teller::Internal

namespace Teller {
// 文字列リテラル専用
class AssetPath {
public:
  template <std::size_t N>
  consteval AssetPath(
      const char (&path)[N],
      std::source_location location = std::source_location::current())
      : path_(path, N - 1), location_(location),
        embedded_(Internal::findEmbeddedAsset(path_, location.file_name())) {}

  // char配列の変数を拒否
  template <std::size_t N> AssetPath(char (&path)[N]) = delete;

  [[nodiscard]] constexpr std::string_view path() const noexcept {
    return path_;
  }

  [[nodiscard]] constexpr const std::source_location &
  location() const noexcept {
    return location_;
  }

  [[nodiscard]] constexpr const Internal::EmbeddedAsset *
  embedded() const noexcept { // 未埋め込みならnullptr
    return embedded_;
  }

private:
  std::string_view path_;
  std::source_location location_;
  const Internal::EmbeddedAsset *embedded_;
};
} // namespace Teller

namespace Teller::Internal {
inline constexpr std::size_t maxImageFrames = 256;

// MSVCのC7595回避
template <std::size_t I> using AssetPathAt = AssetPath;

// 先頭の基底クラス専用
struct AssetPathStorage {
  std::vector<AssetPath> paths;
};

template <class Derived, class Indices> struct AssetPathListConstructor;

// AssetPathへの暗黙変換用
template <class Derived, std::size_t... I>
struct AssetPathListConstructor<Derived, std::index_sequence<I...>> {
  AssetPathListConstructor() = default;

  AssetPathListConstructor(AssetPathAt<I>... listed) {
    static_cast<AssetPathStorage &>(static_cast<Derived &>(*this)).paths = {
        listed...};
  }
};

template <class Counts> struct AssetPathListFrom;

// 1個の場合はAssetPathを使用
template <std::size_t... K>
struct AssetPathListFrom<std::index_sequence<K...>>
    : AssetPathStorage,
      AssetPathListConstructor<AssetPathListFrom<std::index_sequence<K...>>,
                               std::make_index_sequence<K + 2>>... {
  using AssetPathListConstructor<
      AssetPathListFrom<std::index_sequence<K...>>,
      std::make_index_sequence<K + 2>>::AssetPathListConstructor...;

  template <class... Paths>
    requires(sizeof...(Paths) > maxImageFrames)
  AssetPathListFrom(Paths &&...) {
    static_assert(sizeof...(Paths) <= maxImageFrames,
                  "Teller::Image needs 256 frames or fewer");
  }
};

using AssetPathList =
    AssetPathListFrom<std::make_index_sequence<maxImageFrames - 1>>;
} // namespace Teller::Internal
