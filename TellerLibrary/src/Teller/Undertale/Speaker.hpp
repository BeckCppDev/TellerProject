#pragma once

#include <Teller/Asset/AssetPath.hpp>

#include <concepts>
#include <memory>

namespace Teller {
namespace Internal {
struct SpeakerState;
struct SpeakerAccess;
} // namespace Internal

// 話者(表情ごとに1つ)
class Speaker {
public:
  explicit Speaker(AssetPath voice);
  explicit Speaker(AssetPath voice, AssetPath face);
  virtual ~Speaker();

  Speaker(const Speaker &) = delete;
  Speaker &operator=(const Speaker &) = delete;
  Speaker(Speaker &&) = delete;
  Speaker &operator=(Speaker &&) = delete;

  // 段落の先頭の＊(初期値はtrue)
  [[nodiscard]] virtual bool isAsterisk() const;
  virtual void setAsterisk(bool asterisk);
  // boolの誤渡し防止
  template <typename T>
    requires(!std::same_as<T, bool>)
  void setAsterisk(T) = delete;

private:
  friend struct Internal::SpeakerAccess;

  std::unique_ptr<Internal::SpeakerState> state_;
};
} // namespace Teller
