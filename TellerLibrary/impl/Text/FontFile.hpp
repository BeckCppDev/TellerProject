#pragma once

#include <memory>
#include <string_view>
#include <vector>

// stb_truetypeの型はFontFile.cpp専用
namespace Teller::Internal {
struct GlyphStyle {
  bool antialias = false;
  bool bold = false;
  bool italic = false;
  int outline = 0; // 0より大きければ縁取りのみ

  [[nodiscard]] bool operator==(const GlyphStyle &) const noexcept = default;
};

struct GlyphBitmap {
  std::vector<unsigned char> alpha; // 0〜255
  int width = 0;
  int height = 0;

  // 原点からの左上の位置(下が正)
  int left = 0;
  int top = 0;

  int advance = 0;
};

// SDL3_ttfと同じ基準
struct LineMetrics {
  int ascent = 0;
  int descent = 0; // 下方向は負
  int height = 0;
  int lineSkip = 0;

  // 行の上端が原点
  int underlineTop = 0;
  int strikethroughTop = 0;
  int lineThickness = 1;
};

class FontFile {
public:
  // 失敗時はnullptr(.ttcは先頭のフォント)
  [[nodiscard]] static std::unique_ptr<FontFile>
  open(std::vector<unsigned char> bytes);

  ~FontFile();

  FontFile(const FontFile &) = delete;
  FontFile &operator=(const FontFile &) = delete;

  [[nodiscard]] int glyphIndex(char32_t codepoint) const; // なければ0

  // 英語のファミリー名と比較
  [[nodiscard]] bool isFamily(std::string_view name) const;

  // sizeは1emのpx
  [[nodiscard]] int kerning(int leftGlyph, int rightGlyph, double size) const;

  [[nodiscard]] LineMetrics lineMetrics(double size, int outline = 0) const;

  // 整数サイズは埋め込みビットマップを優先
  [[nodiscard]] GlyphBitmap render(int glyph, double size,
                                   const GlyphStyle &style) const;

private:
  struct Impl;

  explicit FontFile(std::unique_ptr<Impl> impl);

  std::unique_ptr<Impl> impl_;
};
} // namespace Teller::Internal
