#include <Asset/AssetFiles.hpp>

#include <SDL3/SDL.h>

#include <set>
#include <utility>

namespace Teller::Internal {
// 日本語パスの文字化け対策
std::filesystem::path toPath(std::string_view utf8) {
  return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string toUtf8(const std::filesystem::path &path) {
  const std::u8string text = path.lexically_normal().u8string();
  return std::string(text.begin(), text.end());
}

std::string resolveAssetPath(const std::filesystem::path &writtenPath,
                             const std::filesystem::path &sourceDirectory) {
  if (const char *basePath = SDL_GetBasePath()) {
    // 絶対パスはそのまま
    const std::string besideExecutable = toUtf8(toPath(basePath) / writtenPath);
    if (SDL_GetPathInfo(besideExecutable.c_str(), nullptr)) {
      return besideExecutable;
    }
  }
  return toUtf8(sourceDirectory / writtenPath);
}

SDL_IOStream *openAsset(const EmbeddedAsset *embedded,
                        const std::filesystem::path &writtenPath,
                        const std::filesystem::path &sourceDirectory,
                        std::string &shownPath) {
  if (embedded != nullptr) {
    shownPath = toUtf8(writtenPath) + " (embedded)";
    return SDL_IOFromConstMem(embedded->data, embedded->size);
  }
  shownPath = resolveAssetPath(writtenPath, sourceDirectory);
  return SDL_IOFromFile(shownPath.c_str(), "rb");
}

void warnLoadFailed([[maybe_unused]] const char *where,
                    [[maybe_unused]] const std::string &path,
                    [[maybe_unused]] const char *reason) {
#ifndef NDEBUG
  // 破棄順対策
  static auto *warned = new std::set<std::pair<std::string, std::string>>;
  if (warned->emplace(where, path).second) {
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s: cannot load %s: %s", where,
                path.c_str(), reason);
  }
#endif
}
} // namespace Teller::Internal
