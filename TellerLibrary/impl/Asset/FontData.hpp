#pragma once

#include <Graphics/DrawBus.hpp>
#include <Text/FontFile.hpp>

#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>

namespace Teller::Internal
{
  // 文字の絵の使い回しのキー
  // 色は描くときに掛けるのでキーに含めない
  struct GlyphKey
  {
    int glyph = 0;

    // 1emのピクセル数
    double size = 0.0;

    GlyphStyle style;

    [[nodiscard]] bool operator==(const GlyphKey&) const noexcept = default;
  };

  struct GlyphKeyHash
  {
    std::size_t operator()(const GlyphKey& key) const noexcept
    {
      std::size_t hash = std::hash<int>{}(key.glyph);
      const auto mix = [&hash](std::size_t value)
      {
        hash ^= value + 0x9E3779B97F4A7C15ull + (hash << 6) + (hash >> 2);
      };
      mix(std::hash<double>{}(key.size));
      mix(std::hash<int>{}(key.style.outline));
      mix((key.style.antialias ? 1u : 0u) | (key.style.bold ? 2u : 0u) | (key.style.italic ? 4u : 0u));
      return hash;
    }
  };

  // 下線と取り消し線の四角の使い回しのキー
  struct LineImageKey
  {
    int width = 0;
    int height = 0;

    [[nodiscard]] auto operator<=>(const LineImageKey&) const noexcept = default;
  };

  // 1文字分の絵と位置
  struct CachedGlyph
  {
    // 空白などの何も描かない文字はnullptr
    std::shared_ptr<ImageData> image;
    int left = 0;
    int top = 0;
    int advance = 0;
  };

  // Asset::font()で指定したフォントのファイル
  struct FontData
  {
    FontData(const void* source, std::filesystem::path writtenPath, std::filesystem::path sourceDirectory);

    // フォントを指定したAsset
    const void* source;

    std::filesystem::path writtenPath;
    std::filesystem::path sourceDirectory;

    // 読み込むまではnullptr
    std::unique_ptr<FontFile> file;

    // 文の最初のshow()からの自動の読み込みを1回に限る
    bool loadAttempted = false;

    std::unordered_map<GlyphKey, CachedGlyph, GlyphKeyHash> glyphs;
    std::map<LineImageKey, std::shared_ptr<ImageData>> lineImages;
  };

  // 失敗したときはログを出してfalseを返す
  bool loadFont(FontData& font);
}
