#pragma once

#include <cstddef>
#include <string_view>

namespace Teller::Internal {
struct EmbeddedAsset {
  const unsigned char *data;
  std::size_t size;
};

// 終端のヌル文字を含む
inline constexpr std::size_t assetNameCapacity = 260;
inline constexpr std::size_t assetFullPathCapacity = 1024;

enum class AssetNameResult {
  ok,
  outsideProject,
  tooLong,
};

[[nodiscard]] constexpr char toSlash(char c) noexcept {
  return c == '\\' ? '/' : c;
}

[[nodiscard]] constexpr char toLowerAscii(char c) noexcept {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// Windowsは大文字小文字の区別なし
[[nodiscard]] constexpr bool isSamePathChar(char a, char b) noexcept {
#ifdef _WIN32
  a = toLowerAscii(a);
  b = toLowerAscii(b);
#endif
  return toSlash(a) == toSlash(b);
}

[[nodiscard]] constexpr bool isAbsolutePath(std::string_view path) noexcept {
  return (!path.empty() && (path[0] == '/' || path[0] == '\\')) ||
         (path.size() >= 2 && path[1] == ':');
}

// パスの正規化(容量不足ならfalse)
template <std::size_t Capacity>
constexpr bool appendNormalizedPath(std::string_view path,
                                    char (&out)[Capacity],
                                    std::size_t &length) noexcept {
  if (length == 0 && !path.empty() && (path[0] == '/' || path[0] == '\\')) {
    out[length++] = '/';
  }

  // ..で戻れる上限
  const auto rootLength = [&out, &length]() -> std::size_t {
    if (length >= 1 && out[0] == '/') {
      return 1;
    }
    if (length >= 2 && out[1] == ':') {
      return 2;
    }
    return 0;
  };

  std::size_t begin = 0;
  while (begin <= path.size()) {
    std::size_t end = begin;
    while (end < path.size() && path[end] != '/' && path[end] != '\\') {
      ++end;
    }
    const std::string_view segment = path.substr(begin, end - begin);
    begin = end + 1;

    if (segment.empty() || segment == ".") {
      continue;
    }
    if (segment == "..") {
      const std::size_t limit = rootLength();
      while (length > limit && out[length - 1] != '/') {
        --length;
      }
      if (length > limit) {
        --length;
      }
      continue;
    }

    if (length > 0 && out[length - 1] != '/') {
      if (length >= Capacity - 1) {
        return false;
      }
      out[length++] = '/';
    }
    if (length + segment.size() >= Capacity) {
      return false;
    }
    for (const char c : segment) {
      out[length++] = c;
    }
  }
  out[length] = '\0';
  return true;
}

// ソースからの相対パスをroot基準に変換
// 例: C:/Mod/enemy/enemy.cppのface.png -> enemy/face.png
template <std::size_t Capacity>
constexpr AssetNameResult
makeAssetName(std::string_view root, std::string_view sourceFile,
              std::string_view path, char (&name)[Capacity],
              std::size_t &nameLength) noexcept {
  char full[assetFullPathCapacity]{};
  std::size_t fullLength = 0;
  if (!isAbsolutePath(path)) {
    const std::size_t slash = sourceFile.find_last_of("/\\");
    const std::string_view folder = slash == std::string_view::npos
                                        ? std::string_view{}
                                        : sourceFile.substr(0, slash);
    if (!appendNormalizedPath(folder, full, fullLength)) {
      return AssetNameResult::tooLong;
    }
  }
  if (!appendNormalizedPath(path, full, fullLength)) {
    return AssetNameResult::tooLong;
  }

  char normalizedRoot[assetFullPathCapacity]{};
  std::size_t rootLength = 0;
  if (!appendNormalizedPath(root, normalizedRoot, rootLength)) {
    return AssetNameResult::tooLong;
  }

  if (fullLength <= rootLength + 1 || full[rootLength] != '/') {
    return AssetNameResult::outsideProject;
  }
  for (std::size_t i = 0; i < rootLength; ++i) {
    if (!isSamePathChar(full[i], normalizedRoot[i])) {
      return AssetNameResult::outsideProject;
    }
  }

  nameLength = fullLength - rootLength - 1;
  if (nameLength >= Capacity) {
    return AssetNameResult::tooLong;
  }
  for (std::size_t i = 0; i < nameLength; ++i) {
    name[i] = full[rootLength + 1 + i];
  }
  name[nameLength] = '\0';
  return AssetNameResult::ok;
}

[[nodiscard]] constexpr bool
isEmbeddableExtension(std::string_view path) noexcept {
  const std::size_t dot = path.find_last_of('.');
  const std::size_t slash = path.find_last_of("/\\");
  if (dot == std::string_view::npos ||
      (slash != std::string_view::npos && dot < slash)) {
    return false;
  }
  const std::string_view extension = path.substr(dot + 1);
  constexpr std::string_view allowed[] = {"png", "ttf", "ttc", "otf",
                                          "ogg", "mp3", "wav", "flac"};
  for (const std::string_view candidate : allowed) {
    if (candidate.size() != extension.size()) {
      continue;
    }
    bool same = true;
    for (std::size_t i = 0; i < candidate.size(); ++i) {
      if (toLowerAscii(extension[i]) != candidate[i]) {
        same = false;
        break;
      }
    }
    if (same) {
      return true;
    }
  }
  return false;
}
} // namespace Teller::Internal
