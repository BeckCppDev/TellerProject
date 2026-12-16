#include "AssetScanner.hpp"

#include <Teller/Asset/AssetEmbedding.hpp>

#include <algorithm>
#include <cstddef>

namespace Teller::AssetEmbedder {
namespace {
struct Literal {
  std::string value;
  bool usable = false;
  std::size_t file = 0;
};

bool isIdentifierStart(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
         static_cast<unsigned char>(c) >= 0x80;
}

bool isIdentifierChar(char c) {
  return isIdentifierStart(c) || (c >= '0' && c <= '9');
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

int hexValue(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

void appendUtf8(std::string &out, unsigned long code) {
  if (code < 0x80) {
    out += static_cast<char>(code);
  } else if (code < 0x800) {
    out += static_cast<char>(0xC0 | (code >> 6));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else if (code < 0x10000) {
    out += static_cast<char>(0xE0 | (code >> 12));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (code >> 18));
    out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  }
}

// 戻り値は閉じる"の次の位置
std::size_t readQuoted(std::string_view text, std::size_t position,
                       std::string &value) {
  ++position;
  while (position < text.size() && text[position] != '"' &&
         text[position] != '\n') {
    const char c = text[position++];
    if (c != '\\' || position >= text.size()) {
      value += c;
      continue;
    }

    const char escaped = text[position++];
    switch (escaped) {
    case 'n':
      value += '\n';
      break;
    case 't':
      value += '\t';
      break;
    case 'r':
      value += '\r';
      break;
    case 'a':
      value += '\a';
      break;
    case 'b':
      value += '\b';
      break;
    case 'f':
      value += '\f';
      break;
    case 'v':
      value += '\v';
      break;
    case 'x': {
      unsigned code = 0;
      while (position < text.size() && hexValue(text[position]) >= 0) {
        code = code * 16 + static_cast<unsigned>(hexValue(text[position++]));
      }
      value += static_cast<char>(code & 0xFF);
      break;
    }
    case 'u':
    case 'U': {
      const int digits = escaped == 'u' ? 4 : 8;
      unsigned long code = 0;
      for (int i = 0; i < digits && position < text.size() &&
                      hexValue(text[position]) >= 0;
           ++i) {
        code =
            code * 16 + static_cast<unsigned long>(hexValue(text[position++]));
      }
      appendUtf8(value, code);
      break;
    }
    default:
      if (escaped >= '0' && escaped <= '7') {
        unsigned code = static_cast<unsigned>(escaped - '0');
        for (int i = 0; i < 2 && position < text.size() &&
                        text[position] >= '0' && text[position] <= '7';
             ++i) {
          code = code * 8 + static_cast<unsigned>(text[position++] - '0');
        }
        value += static_cast<char>(code & 0xFF);
      } else {
        value += escaped;
      }
      break;
    }
  }
  return position < text.size() ? position + 1 : position;
}

// R"区切り(中身)区切り"
std::size_t readRaw(std::string_view text, std::size_t position,
                    std::string &value) {
  const std::size_t open = text.find('(', position);
  if (open == std::string_view::npos) {
    return text.size();
  }
  const std::string closing =
      ")" + std::string(text.substr(position + 1, open - position - 1)) + "\"";
  const std::size_t close = text.find(closing, open + 1);
  if (close == std::string_view::npos) {
    return text.size();
  }
  value = std::string(text.substr(open + 1, close - open - 1));
  return close + closing.size();
}

std::size_t skipCharLiteral(std::string_view text, std::size_t position) {
  ++position;
  while (position < text.size() && text[position] != '\'' &&
         text[position] != '\n') {
    position += text[position] == '\\' ? 2 : 1;
  }
  return position < text.size() ? position + 1 : position;
}

// 対応形式: line 12 "file" / # 12 "file" 2
std::string readLineDirective(std::string_view line) {
  std::size_t position = 1;
  while (position < line.size() &&
         (line[position] == ' ' || line[position] == '\t')) {
    ++position;
  }
  if (line.substr(position, 4) == "line") {
    position += 4;
  }
  while (position < line.size() &&
         (line[position] == ' ' || line[position] == '\t')) {
    ++position;
  }
  if (position >= line.size() || !isDigit(line[position])) {
    return {};
  }
  while (position < line.size() && isDigit(line[position])) {
    ++position;
  }
  const std::size_t quote = line.find('"', position);
  if (quote == std::string_view::npos) {
    return {};
  }
  std::string file;
  readQuoted(line, quote, file);
  return file;
}

bool hasControlChar(const std::string &value) {
  return std::any_of(value.begin(), value.end(), [](char c) {
    return static_cast<unsigned char>(c) < 0x20;
  });
}
} // namespace

ScanResult scanPreprocessed(std::string_view text) {
  std::vector<std::string> files(1);
  std::vector<Literal> literals;
  std::size_t currentFile = 0;
  bool atLineStart = true;
  bool previousWasString = false;

  std::size_t position = 0;
  while (position < text.size()) {
    const char c = text[position];
    if (c == '\n') {
      atLineStart = true;
      ++position;
      continue;
    }
    if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
      ++position;
      continue;
    }

    // pragmaなどを除外
    if (atLineStart && c == '#') {
      std::size_t end = text.find('\n', position);
      if (end == std::string_view::npos) {
        end = text.size();
      }
      std::string file =
          readLineDirective(text.substr(position, end - position));
      if (!file.empty()) {
        const auto found = std::find(files.begin(), files.end(), file);
        currentFile = static_cast<std::size_t>(found - files.begin());
        if (found == files.end()) {
          files.push_back(std::move(file));
        }
      }
      position = end;
      continue;
    }
    atLineStart = false;

    const std::size_t start = position;
    bool isString = false;
    bool usable = false;
    std::string value;
    if (isIdentifierStart(c)) {
      while (position < text.size() && isIdentifierChar(text[position])) {
        ++position;
      }
      const std::string_view word = text.substr(start, position - start);
      const bool isPrefix = word == "R" || word == "u8" || word == "u" ||
                            word == "U" || word == "L" || word == "u8R" ||
                            word == "uR" || word == "UR" || word == "LR";
      if (isPrefix && position < text.size() && text[position] == '"') {
        position = word.back() == 'R' ? readRaw(text, position, value)
                                      : readQuoted(text, position, value);
        isString = true;

        usable = word == "R"; // char以外を除外
      }
    } else if (c == '"') {
      position = readQuoted(text, position, value);
      isString = true;
      usable = true;
    } else if (c == '\'') {
      position = skipCharLiteral(text, position);
    } else if (isDigit(c) || (c == '.' && position + 1 < text.size() &&
                              isDigit(text[position + 1]))) {
      while (position < text.size() &&
             (isIdentifierChar(text[position]) || text[position] == '.' ||
              text[position] == '\'')) {
        ++position;
      }
    } else {
      ++position;
    }

    // 隣接する文字列リテラルの連結
    if (isString) {
      if (previousWasString) {
        literals.back().value += value;
        literals.back().usable = literals.back().usable && usable;
      } else {
        literals.push_back({std::move(value), usable, currentFile});
      }
    }
    previousWasString = isString;
  }

  ScanResult result;
  for (Literal &literal : literals) {
    if (!literal.usable || hasControlChar(literal.value) ||
        !Internal::isEmbeddableExtension(literal.value)) {
      continue;
    }
    result.literals.push_back({files[literal.file], std::move(literal.value)});
  }
  files.erase(files.begin());
  result.files = std::move(files);
  return result;
}
} // namespace Teller::AssetEmbedder
