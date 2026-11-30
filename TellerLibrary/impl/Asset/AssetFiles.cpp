#include <Asset/AssetFiles.hpp>

#include <SDL3/SDL.h>

namespace Teller::Internal
{
  std::filesystem::path toPath(std::string_view utf8)
  {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
  }

  std::string toUtf8(const std::filesystem::path& path)
  {
    const std::u8string text = path.lexically_normal().u8string();
    return std::string(text.begin(), text.end());
  }

  // 絶対パスは演算子/がそのまま返す
  std::string resolveAssetPath(const std::filesystem::path& writtenPath, const std::filesystem::path& sourceDirectory)
  {
    if (const char* basePath = SDL_GetBasePath())
    {
      const std::string besideExecutable = toUtf8(toPath(basePath) / writtenPath);
      if (SDL_GetPathInfo(besideExecutable.c_str(), nullptr))
      {
        return besideExecutable;
      }
    }
    return toUtf8(sourceDirectory / writtenPath);
  }
}
