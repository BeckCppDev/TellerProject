#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Audio/Audio.hpp>
#include <Teller/Audio/Channel.hpp>
#include <Teller/Graphics/Image.hpp>
#include <Teller/Graphics/Layer.hpp>
#include <Teller/Undertale/Speaker.hpp>

#include <memory>
#include <optional>

namespace Teller::Internal {
struct SpeakerState {
  explicit SpeakerState(AssetPath voice) : voice(voice) {}
  SpeakerState(AssetPath voice, AssetPath face) : voice(voice), face(face) {}

  AssetPath voice;
  std::optional<AssetPath> face; // 顔なしならnullopt
  bool asterisk = true;

  // 初回の使用時に作成(初期化順対策)
  std::unique_ptr<Audio> audio;
  std::unique_ptr<Image> faceImage;

  Audio &audioOn(Channel &channel) {
    if (audio == nullptr) {
      audio = std::make_unique<Audio>(channel, voice);
    }
    return *audio;
  }

  // faceが必要
  Image &faceOn(Layer &layer) {
    if (faceImage == nullptr) {
      faceImage = std::make_unique<Image>(layer, *face);
    }
    return *faceImage;
  }
};

struct SpeakerAccess {
  [[nodiscard]] static SpeakerState &stateOf(const Speaker &speaker) {
    return *speaker.state_;
  }
};
} // namespace Teller::Internal
