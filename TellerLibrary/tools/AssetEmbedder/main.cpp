// ソース中のアセットの収集と埋め込み用コードの生成
#include "AssetScanner.hpp"
#include "CompileCommands.hpp"
#include "EmbeddedSource.hpp"

#include <Teller/Asset/AssetEmbedding.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

namespace {
using namespace Teller::AssetEmbedder;

struct Options {
  std::string compileCommands;
  std::string target;
  std::string root;
  std::string work;
  std::string outputDir;
  unsigned jobs = 0;
  bool verbose = false;
};

std::optional<Options> parseOptions(int argc, char **argv) {
  Options options;
  const std::map<std::string_view, std::string *> fields{
      {"--compile-commands", &options.compileCommands},
      {"--target", &options.target},
      {"--root", &options.root},
      {"--work", &options.work},
      {"--output-dir", &options.outputDir},
  };
  for (int i = 1; i < argc; ++i) {
    const std::string_view argument = argv[i];
    if (argument == "--verbose") {
      options.verbose = true;
      continue;
    }
    if (i + 1 >= argc) {
      return std::nullopt;
    }
    if (argument == "--jobs") {
      options.jobs =
          static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
      continue;
    }
    const auto found = fields.find(argument);
    if (found == fields.end()) {
      return std::nullopt;
    }
    *found->second = argv[++i];
  }
  for (const auto &[name, field] : fields) {
    if (field->empty()) {
      return std::nullopt;
    }
  }
  return options;
}

void printError(const std::string &message) {
  std::fprintf(stderr, "TellerAssetEmbedder: error: %s\n", message.c_str());
}

// 不要な再コンパイルの回避
bool writeIfChanged(const std::filesystem::path &path,
                    const std::string &content) {
  if (const std::optional<std::string> current = readTextFile(path);
      current && *current == content) {
    return true;
  }
  std::ofstream stream(path, std::ios::binary);
  stream << content;
  return static_cast<bool>(stream);
}

// 未作成のファイルも対象
bool isInside(const std::filesystem::path &file,
              const std::filesystem::path &folder) {
  const auto normalize = [](const std::filesystem::path &path) {
    std::string text = toUtf8(path);
#ifdef _WIN32
    std::transform(text.begin(), text.end(), text.begin(),
                   [](char c) { return Teller::Internal::toLowerAscii(c); });
#endif
    return text;
  };
  const std::string fileText = normalize(file);
  const std::string folderText = normalize(folder);
  return fileText.size() > folderText.size() &&
         fileText.compare(0, folderText.size(), folderText) == 0 &&
         fileText[folderText.size()] == '/';
}

std::string toHex(std::uint64_t value) {
  std::ostringstream stream;
  stream << std::hex << value;
  return stream.str();
}

// 前回の結果の再利用
namespace Cache {
constexpr std::string_view version = "TellerAssetEmbedderCache 1";

std::optional<std::vector<FoundLiteral>> load(const std::filesystem::path &path,
                                              const std::string &command) {
  std::error_code error;
  const auto cacheTime = std::filesystem::last_write_time(path, error);
  if (error) {
    return std::nullopt;
  }
  const std::optional<std::string> text = readTextFile(path);
  if (!text) {
    return std::nullopt;
  }

  std::istringstream lines(*text);
  std::string line;
  if (!std::getline(lines, line) || line != version) {
    return std::nullopt;
  }
  std::vector<FoundLiteral> literals;
  bool commandMatched = false;
  while (std::getline(lines, line)) {
    const std::size_t tab = line.find('\t');
    if (tab == std::string::npos) {
      return std::nullopt;
    }
    const std::string_view kind = std::string_view(line).substr(0, tab);
    const std::string rest = line.substr(tab + 1);
    if (kind == "command") {
      commandMatched = rest == command;
    } else if (kind == "file") {
      const auto fileTime =
          std::filesystem::last_write_time(toPath(rest), error);
      if (error || fileTime > cacheTime) {
        return std::nullopt;
      }
    } else if (kind == "literal") {
      const std::size_t second = rest.find('\t');
      if (second == std::string::npos) {
        return std::nullopt;
      }
      literals.push_back({rest.substr(0, second), rest.substr(second + 1)});
    }
  }
  if (!commandMatched) {
    return std::nullopt;
  }
  return literals;
}

void save(const std::filesystem::path &path, const std::string &command,
          const ScanResult &result) {
  // 改行とタブは保存不可
  const auto storable = [](std::string_view text) {
    return text.find_first_of("\t\r\n") == std::string_view::npos;
  };
  if (!storable(command)) {
    return;
  }
  std::string text(version);
  text += "\ncommand\t" + command + "\n";
  std::error_code error;
  for (const std::string &file : result.files) {
    if (!storable(file)) {
      return;
    }

    // <built-in>などを除外
    if (!std::filesystem::is_regular_file(toPath(file), error)) {
      continue;
    }
    text += "file\t" + file + "\n";
  }
  for (const FoundLiteral &literal : result.literals) {
    if (!storable(literal.sourceFile)) {
      return;
    }
    text += "literal\t" + literal.sourceFile + "\t" + literal.value + "\n";
  }
  std::ofstream stream(path, std::ios::binary);
  stream << text;
}
} // namespace Cache

struct ScanTask {
  const CompileCommand *command = nullptr;
  std::filesystem::path cache;
  std::filesystem::path preprocessed;
  std::filesystem::path log;

  bool ok = false;
  bool cached = false;
  std::string error;
  std::vector<FoundLiteral> literals;
};

void runTask(ScanTask &task) {
  if (std::optional<std::vector<FoundLiteral>> literals =
          Cache::load(task.cache, task.command->command)) {
    task.literals = std::move(*literals);
    task.ok = true;
    task.cached = true;
    return;
  }

  if (!preprocess(*task.command, task.preprocessed, task.log)) {
    task.error = "preprocessing failed: " + task.command->file;
    if (const std::optional<std::string> text = readTextFile(task.log)) {
      task.error += "\n" + *text;
    }
    return;
  }
  const std::optional<std::string> text = readTextFile(task.preprocessed);
  if (!text) {
    task.error = "cannot read the preprocessed output of " + task.command->file;
    return;
  }

  ScanResult result = scanPreprocessed(*text);
  Cache::save(task.cache, task.command->command, result);
  task.literals = std::move(result.literals);
  task.ok = true;

  // 容量削減
  std::error_code error;
  std::filesystem::remove(task.preprocessed, error);
  std::filesystem::remove(task.log, error);
}

void runTasks(std::vector<ScanTask> &tasks, unsigned jobs) {
  if (jobs == 0) {
    jobs = std::max(1u, std::thread::hardware_concurrency());
  }
  jobs = std::min<unsigned>(
      jobs, static_cast<unsigned>(std::max<std::size_t>(1, tasks.size())));

  std::atomic<std::size_t> next = 0;
  std::vector<std::thread> workers;
  for (unsigned i = 0; i < jobs; ++i) {
    workers.emplace_back([&tasks, &next]() {
      for (std::size_t index = next++; index < tasks.size(); index = next++) {
        runTask(tasks[index]);
      }
    });
  }
  for (std::thread &worker : workers) {
    worker.join();
  }
}
} // namespace

int main(int argc, char **argv) {
  const auto started = std::chrono::steady_clock::now();
  const std::optional<Options> options = parseOptions(argc, argv);
  if (!options) {
    printError("usage: TellerAssetEmbedder --compile-commands <file> --target "
               "<name> --root <dir> --work <dir> --output-dir <dir> [--jobs "
               "<n>] [--verbose]");
    return 1;
  }

  const std::optional<std::vector<CompileCommand>> commands =
      readCompileCommands(toPath(options->compileCommands));
  if (!commands) {
    printError("cannot read " + options->compileCommands);
    return 1;
  }

  const std::filesystem::path outputDir = toPath(options->outputDir);
  const std::filesystem::path work = toPath(options->work);
  std::error_code error;
  std::filesystem::create_directories(work, error);
  std::filesystem::create_directories(outputDir, error);

  std::vector<ScanTask> tasks;
  bool release = false;
  for (const CompileCommand &command : *commands) {
    if (!belongsToTarget(command, options->target)) {
      continue;
    }

    if (isInside(toPath(command.file), outputDir)) { // 生成した.cppを除外
      continue;
    }
    release = release || definesNdebug(command);

    const std::string key =
        toHex(makeAssetId(command.file + "\n" + command.output));
    ScanTask task;
    task.command = &command;
    task.cache = work / (key + ".cache");
    task.preprocessed = work / (key + ".i");
    task.log = work / (key + ".log");
    tasks.push_back(std::move(task));
  }
  if (tasks.empty()) {
    printError("no compile command for " + options->target + " in " +
               options->compileCommands);
    return 1;
  }

  runTasks(tasks, options->jobs);

  std::map<std::string, std::string> candidates; // 名前と参照元のソース
  std::size_t cachedCount = 0;
  for (const ScanTask &task : tasks) {
    if (!task.ok) {
      printError(task.error);
      return 1;
    }
    cachedCount += task.cached ? 1 : 0;

    for (const FoundLiteral &literal : task.literals) {
      // エラーはAssetPathで検出
      char name[Teller::Internal::assetNameCapacity]{};
      std::size_t length = 0;
      if (Teller::Internal::makeAssetName(options->root, literal.sourceFile,
                                          literal.value, name, length) !=
          Teller::Internal::AssetNameResult::ok) {
        continue;
      }
      const std::string assetName(name, length);
      if (candidates.contains(assetName)) {
        continue;
      }

      try {
        if (!std::filesystem::is_regular_file(
                toPath(options->root) / toPath(assetName), error)) {
          continue;
        }
      } catch (const std::exception &) { // 不正なUTF-8など
        continue;
      }
      candidates.emplace(assetName, literal.sourceFile);
    }
  }

  std::vector<EmbeddedFile> files;
  for (const auto &[name, sourceFile] : candidates) {
    EmbeddedFile file{name, makeAssetId(name), {}};
    if (release) {
      const std::optional<std::string> data =
          readTextFile(toPath(options->root) / toPath(name));
      if (!data) {
        printError("cannot read " + name + " written in " + sourceFile);
        return 1;
      }
      file.data.assign(data->begin(), data->end());
    }
    files.push_back(std::move(file));
  }

  for (std::size_t i = 0; i < files.size(); ++i) {
    for (std::size_t j = i + 1; j < files.size(); ++j) {
      if (files[i].id == files[j].id) {
        printError("asset ids collide: " + files[i].name + " and " +
                   files[j].name);
        return 1;
      }
    }
  }

  if (!writeIfChanged(outputDir / toPath(std::string(headerFileName)),
                      makeHeader(files, release, options->root))) {
    printError("cannot write the header in " + options->outputDir);
    return 1;
  }
  for (std::size_t shard = 0; shard < shardCount; ++shard) {
    if (!writeIfChanged(outputDir / toPath(shardFileName(shard)),
                        makeShard(files, shard, release))) {
      printError("cannot write " + shardFileName(shard));
      return 1;
    }
  }

  if (options->verbose) {
    const auto elapsed = std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    std::printf("TellerAssetEmbedder: %zu sources (%zu cached), %zu assets, "
                "%s, %.0f ms\n",
                tasks.size(), cachedCount, files.size(),
                release ? "release" : "debug", elapsed);
  }
  return 0;
}
