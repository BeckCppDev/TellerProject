#include <Teller/Asset/Asset.hpp>

#include <Asset/AssetFiles.hpp>
#include <Asset/FontData.hpp>
#include <Audio/AudioBus.hpp>

#include <SDL3/SDL.h>

#include <filesystem>
#include <string>
#include <unordered_map>

namespace Teller::Internal
{
  struct AssetState
  {
    // キーは、書かれたパスをfont()やaudio()を書いたcppのフォルダで補ったもの
    std::unordered_map<std::string, std::shared_ptr<FontData>> fonts;
    std::unordered_map<std::string, std::shared_ptr<SoundData>> sounds;
  };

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

  namespace
  {
    // keyは同じファイルを見分けるのに使う
    struct WrittenPath
    {
      std::filesystem::path writtenPath;
      std::filesystem::path sourceDirectory;
      std::string key;
    };

    WrittenPath toWrittenPath(const AssetPath& path)
    {
      WrittenPath result;
      result.writtenPath = toPath(path.path());
      result.sourceDirectory = toPath(path.location().file_name()).parent_path();
      result.key = toUtf8(result.sourceDirectory / result.writtenPath);
      return result;
    }
  }
}

namespace Teller
{
  void Internal::AssetStateDeleter::operator()(AssetState* state) const noexcept
  {
    delete state;
  }

  Asset::~Asset()
  {
    Internal::notifyAudioSourceReleased(this);
  }

  // コンストラクタを定数初期化にするため、最初に使うときに作る
  Internal::AssetState& Asset::state()
  {
    if (state_ == nullptr)
    {
      state_.reset(new Internal::AssetState);
    }
    return *state_;
  }

  Font Asset::font(AssetPath path)
  {
    return font(FontConfig{ .path = path });
  }

  // グローバル変数の初期化で呼ばれるのでファイルには触らない
  Font Asset::font(FontConfig config)
  {
    const Internal::WrittenPath written = Internal::toWrittenPath(config.path);

    auto& fonts = state().fonts;
    auto found = fonts.find(written.key);
    if (found == fonts.end())
    {
      const auto data = std::make_shared<Internal::FontData>(this, written.writtenPath, written.sourceDirectory);
      found = fonts.emplace(written.key, data).first;
    }
    return Font(found->second, config);
  }

  Sound Asset::audio(AssetPath path)
  {
    return audio(SoundConfig{ .path = path });
  }

  // グローバル変数の初期化で呼ばれるのでファイルには触らない
  Sound Asset::audio(SoundConfig config)
  {
    const Internal::WrittenPath written = Internal::toWrittenPath(config.path);

    auto& sounds = state().sounds;
    if (const auto found = sounds.find(written.key); found != sounds.end())
    {
      return Sound(found->second);
    }

    const auto data = std::make_shared<Internal::SoundData>(this, written.writtenPath, written.sourceDirectory);
    sounds.emplace(written.key, data);
    return Sound(data);
  }

  void Asset::update()
  {
    Internal::commitPlay(this);
  }
}
