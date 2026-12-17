#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Audio/Channel.hpp>
#include <Teller/Graphics/Image.hpp>
#include <Teller/Graphics/Layer.hpp>
#include <Teller/Input/ButtonState.hpp>
#include <Teller/Text/Font.hpp>
#include <Teller/Text/Text.hpp>
#include <Teller/Undertale/Speaker.hpp>
#include <Teller/Undertale/Talk.hpp>
#include <Teller/Units/Pixels.hpp>

#include <Undertale/TalkState.hpp>

#include <cstddef>
#include <memory>
#include <vector>

namespace Teller::Internal {
// 会話の枠と進行(全てのTalkで共用)
class TalkBox {
public:
  // 参照の保持のみ(初期化順対策)
  TalkBox(Layer &layer, Channel &channel);
  ~TalkBox();

  TalkBox(const TalkBox &) = delete;
  TalkBox &operator=(const TalkBox &) = delete;

  // 次に表示する文から反映
  void setFont(AssetPath path, Pixels size);

  [[nodiscard]] bool isShowing() const { return owner_ != nullptr; }
  [[nodiscard]] bool isShownBy(const Talk *talk) const {
    return owner_ == talk;
  }

  // screensはclose()まで有効であること
  void begin(const Talk *owner, const std::vector<TalkScreen> &screens);

  void close();

  // Speakerのデストラクタ用
  void forget(const Speaker *speaker);

  // 隠蔽前のキーが必要
  void advance(const ButtonState &z, const ButtonState &x);

private:
  void showScreen(std::size_t index);
  void eraseScreen();
  [[nodiscard]] bool isTextFinished() const;
  void warnIfTooManyRows() const;
  void playVoiceForNewLetters();

  Layer &layer_;
  Channel &channel_;

  std::shared_ptr<Font> font_;     // 次に表示する文のフォント
  std::shared_ptr<Font> textFont_; // 表示中の文のフォント(文より長く保持)

  // 最初の会話で作成
  std::unique_ptr<Image> white_;
  std::unique_ptr<Image> black_;

  const Talk *owner_ = nullptr; // 会話中のTalk(なければnullptr)
  const std::vector<TalkScreen> *screens_ = nullptr;
  std::size_t index_ = 0;

  const Speaker *speaker_ = nullptr;
  Image *shownFace_ = nullptr; // 顔なしならnullptr
  std::unique_ptr<Text> text_; // フォントなしと読み込み失敗はnullptr
  int textId_ = -1;
  std::size_t revealedBefore_ = 0; // 声の判定済みの文字数
};
} // namespace Teller::Internal
