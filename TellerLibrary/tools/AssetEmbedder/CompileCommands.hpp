#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Teller::AssetEmbedder {
struct CompileCommand {
  std::string directory;
  std::string command;
  std::string file;
  std::string output;
};

std::filesystem::path toPath(const std::string &utf8);
std::string toUtf8(const std::filesystem::path &path); // 区切りは/

std::optional<std::string> readTextFile(const std::filesystem::path &path);

std::optional<std::vector<CompileCommand>>
readCompileCommands(const std::filesystem::path &path);

bool belongsToTarget(const CompileCommand &command, const std::string &target);

bool definesNdebug(const CompileCommand &command);

// includeと#ifのみ処理
// 失敗時の出力はlog
bool preprocess(const CompileCommand &command,
                const std::filesystem::path &preprocessed,
                const std::filesystem::path &log);
} // namespace Teller::AssetEmbedder
