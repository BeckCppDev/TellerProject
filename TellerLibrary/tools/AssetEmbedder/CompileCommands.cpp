#include "CompileCommands.hpp"

#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string_view>

namespace Teller::AssetEmbedder {
namespace {
// compile_commands.json専用
class JsonReader {
public:
  explicit JsonReader(std::string_view text) : text_(text) {}

  std::optional<std::vector<std::map<std::string, std::string>>>
  readArrayOfObjects() {
    std::vector<std::map<std::string, std::string>> objects;
    skipSpace();
    if (!consume('[')) {
      return std::nullopt;
    }
    skipSpace();
    if (consume(']')) {
      return objects;
    }
    while (true) {
      std::map<std::string, std::string> object;
      if (!readObject(object)) {
        return std::nullopt;
      }
      objects.push_back(std::move(object));
      skipSpace();
      if (consume(']')) {
        return objects;
      }
      if (!consume(',')) {
        return std::nullopt;
      }
      skipSpace();
    }
  }

private:
  bool readObject(std::map<std::string, std::string> &object) {
    if (!consume('{')) {
      return false;
    }
    skipSpace();
    if (consume('}')) {
      return true;
    }
    while (true) {
      skipSpace();
      std::string key;
      if (!readString(key)) {
        return false;
      }
      skipSpace();
      if (!consume(':')) {
        return false;
      }
      skipSpace();
      if (peek() == '"') {
        std::string value;
        if (!readString(value)) {
          return false;
        }
        object.emplace(std::move(key), std::move(value));
      } else if (!skipValue()) {
        return false;
      }
      skipSpace();
      if (consume('}')) {
        return true;
      }
      if (!consume(',')) {
        return false;
      }
    }
  }

  bool readString(std::string &out) {
    if (!consume('"')) {
      return false;
    }
    while (position_ < text_.size()) {
      const char c = text_[position_++];
      if (c == '"') {
        return true;
      }
      if (c != '\\') {
        out += c;
        continue;
      }
      if (position_ >= text_.size()) {
        return false;
      }
      const char escaped = text_[position_++];
      switch (escaped) {
      case 'n':
        out += '\n';
        break;
      case 't':
        out += '\t';
        break;
      case 'r':
        out += '\r';
        break;
      case 'b':
        out += '\b';
        break;
      case 'f':
        out += '\f';
        break;
      case 'u':
        if (!readUnicodeEscape(out)) {
          return false;
        }
        break;
      default:
        out += escaped;
        break;
      }
    }
    return false;
  }

  bool readHex4(unsigned &value) {
    if (position_ + 4 > text_.size()) {
      return false;
    }
    value = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = text_[position_++];
      value <<= 4;
      if (c >= '0' && c <= '9') {
        value |= static_cast<unsigned>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        value |= static_cast<unsigned>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        value |= static_cast<unsigned>(c - 'A' + 10);
      } else {
        return false;
      }
    }
    return true;
  }

  bool readUnicodeEscape(std::string &out) {
    unsigned code = 0;
    if (!readHex4(code)) {
      return false;
    }
    // サロゲートペア
    if (code >= 0xD800 && code <= 0xDBFF && position_ + 6 <= text_.size() &&
        text_[position_] == '\\' && text_[position_ + 1] == 'u') {
      position_ += 2;
      unsigned low = 0;
      if (!readHex4(low)) {
        return false;
      }
      code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
    }
    appendUtf8(out, code);
    return true;
  }

  static void appendUtf8(std::string &out, unsigned code) {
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

  bool skipValue() {
    int depth = 0;
    while (position_ < text_.size()) {
      const char c = peek();
      if (c == '"') {
        std::string ignored;
        if (!readString(ignored)) {
          return false;
        }
        continue;
      }
      if (depth == 0 && (c == ',' || c == '}' || c == ']')) {
        return true;
      }
      if (c == '{' || c == '[') {
        ++depth;
      } else if (c == '}' || c == ']') {
        --depth;
      }
      ++position_;
    }
    return false;
  }

  void skipSpace() {
    while (position_ < text_.size() &&
           (text_[position_] == ' ' || text_[position_] == '\n' ||
            text_[position_] == '\r' || text_[position_] == '\t')) {
      ++position_;
    }
  }

  char peek() const {
    return position_ < text_.size() ? text_[position_] : '\0';
  }

  bool consume(char c) {
    if (peek() != c) {
      return false;
    }
    ++position_;
    return true;
  }

  std::string_view text_;
  std::size_t position_ = 0;
};

std::string withSlashes(std::string text) {
  for (char &c : text) {
    if (c == '\\') {
      c = '/';
    }
  }
  return text;
}

// 引用符内の空白と\"に対応
std::vector<std::string> splitCommand(const std::string &command) {
  std::vector<std::string> arguments;
  std::string current;
  bool inQuotes = false;
  bool hasArgument = false;
  for (std::size_t i = 0; i < command.size(); ++i) {
    const char c = command[i];
    if (c == '\\' && i + 1 < command.size() && command[i + 1] == '"') {
      current += '"';
      hasArgument = true;
      ++i;
    } else if (c == '"') {
      inQuotes = !inQuotes;
      hasArgument = true;
    } else if ((c == ' ' || c == '\t') && !inQuotes) {
      if (hasArgument) {
        arguments.push_back(std::move(current));
        current.clear();
        hasArgument = false;
      }
    } else {
      current += c;
      hasArgument = true;
    }
  }
  if (hasArgument) {
    arguments.push_back(std::move(current));
  }
  return arguments;
}

std::string quote(const std::string &argument) {
  if (!argument.empty() &&
      argument.find_first_of(" \t\"") == std::string::npos) {
    return argument;
  }
  std::string quoted = "\"";
  for (const char c : argument) {
    if (c == '"') {
      quoted += '\\';
    }
    quoted += c;
  }
  quoted += '"';
  return quoted;
}

bool startsWith(std::string_view text, std::string_view prefix) {
  return text.substr(0, prefix.size()) == prefix;
}

bool isMsvcStyle(const std::vector<std::string> &arguments) {
  for (const std::string &argument : arguments) {
    if (startsWith(argument, "/Fo") || startsWith(argument, "-Fo")) {
      return true;
    }
  }
  return false;
}

// プリプロセス用の引数に変換
std::vector<std::string>
toPreprocessArguments(const std::vector<std::string> &arguments,
                      const std::string &preprocessed) {
  std::vector<std::string> result;
  if (isMsvcStyle(arguments)) {
    for (const std::string &argument : arguments) {
      if (argument == "/c" || argument == "-c") {
        continue;
      }
      if (startsWith(argument, "/Fo") || startsWith(argument, "-Fo")) {
        result.push_back("/P");
        result.push_back("/Fi" + preprocessed);
        continue;
      }
      result.push_back(argument);
    }
    return result;
  }

  for (std::size_t i = 0; i < arguments.size(); ++i) {
    const std::string &argument = arguments[i];
    if (argument == "-c") {
      result.push_back("-E");
    } else if (argument == "-o") {
      result.push_back("-o");
      result.push_back(preprocessed);
      ++i;
    } else if (startsWith(argument, "-o") && argument.size() > 2) {
      result.push_back("-o" + preprocessed);
    } else if (argument == "-MD" || argument == "-MMD") {
      // 本来の依存関係ファイルの保護
      continue;
    } else if (argument == "-MF" || argument == "-MT" || argument == "-MQ") {
      ++i;
    } else {
      result.push_back(argument);
    }
  }
  return result;
}

bool runCommand(const std::string &directory,
                const std::vector<std::string> &arguments,
                const std::filesystem::path &log) {
  std::string commandLine;
  for (const std::string &argument : arguments) {
    if (!commandLine.empty()) {
      commandLine += ' ';
    }
    commandLine += quote(argument);
  }
  const std::u8string logText = log.u8string();
  const std::string logPath(logText.begin(), logText.end());

#ifdef _WIN32
  // cmd.exeの引用符除去対策
  const std::string whole = "\"cd /d " + quote(directory) + " && " +
                            commandLine + " > " + quote(logPath) + " 2>&1\"";
  // 日本語パスの文字化け対策
  return _wsystem(toPath(whole).wstring().c_str()) == 0;
#else
  const auto shellQuote = [](const std::string &text) {
    std::string quoted = "'";
    for (const char c : text) {
      quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
    }
    return quoted + "'";
  };
  const std::string whole = "cd " + shellQuote(directory) + " && " +
                            commandLine + " > " + shellQuote(logPath) + " 2>&1";
  return std::system(whole.c_str()) == 0;
#endif
}
} // namespace

// 日本語パスの文字化け対策
std::filesystem::path toPath(const std::string &utf8) {
  return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string toUtf8(const std::filesystem::path &path) {
  const std::u8string text = path.lexically_normal().generic_u8string();
  return std::string(text.begin(), text.end());
}

std::optional<std::string> readTextFile(const std::filesystem::path &path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    return std::nullopt;
  }
  std::ostringstream buffer;
  buffer << stream.rdbuf();
  return buffer.str();
}

std::optional<std::vector<CompileCommand>>
readCompileCommands(const std::filesystem::path &path) {
  const std::optional<std::string> text = readTextFile(path);
  if (!text) {
    return std::nullopt;
  }
  JsonReader reader(*text);
  const auto objects = reader.readArrayOfObjects();
  if (!objects) {
    return std::nullopt;
  }

  std::vector<CompileCommand> commands;
  for (const auto &object : *objects) {
    const auto field = [&object](const char *key) {
      const auto found = object.find(key);
      return found == object.end() ? std::string() : found->second;
    };
    commands.push_back(
        {field("directory"), field("command"), field("file"), field("output")});
  }
  return commands;
}

bool belongsToTarget(const CompileCommand &command, const std::string &target) {
  const std::string output = withSlashes(command.output);
  // CMakeの出力先: CMakeFiles/<ターゲット名>.dir/
  const std::string folder = "CMakeFiles/" + target + ".dir/";
  return startsWith(output, folder) ||
         output.find("/" + folder) != std::string::npos;
}

bool definesNdebug(const CompileCommand &command) {
  const std::vector<std::string> arguments = splitCommand(command.command);
  for (std::size_t i = 0; i < arguments.size(); ++i) {
    const std::string &argument = arguments[i];
    for (const std::string_view prefix : {"/D", "-D"}) {
      std::string_view name;
      if (argument == prefix && i + 1 < arguments.size()) {
        name = arguments[i + 1];
      } else if (startsWith(argument, prefix)) {
        name = std::string_view(argument).substr(prefix.size());
      }
      if (name == "NDEBUG" || startsWith(name, "NDEBUG=")) {
        return true;
      }
    }
  }
  return false;
}

bool preprocess(const CompileCommand &command,
                const std::filesystem::path &preprocessed,
                const std::filesystem::path &log) {
  const std::u8string preprocessedText = preprocessed.u8string();
  std::vector<std::string> arguments = toPreprocessArguments(
      splitCommand(command.command),
      std::string(preprocessedText.begin(), preprocessedText.end()));

  // 初回ビルド対策
  if (!arguments.empty()) {
    arguments.insert(arguments.begin() + 1, isMsvcStyle(arguments)
                                                ? "/DTELLER_ASSET_SCAN"
                                                : "-DTELLER_ASSET_SCAN");
  }
  return runCommand(command.directory, arguments, log);
}
} // namespace Teller::AssetEmbedder
