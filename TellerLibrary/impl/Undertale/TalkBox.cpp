#include <Undertale/TalkBox.hpp>

#include <Graphics/DrawBus.hpp>
#include <Graphics/ImageState.hpp>
#include <Text/FontState.hpp>
#include <Text/TextState.hpp>
#include <Undertale/SpeakerState.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <utility>

namespace Teller::Internal {
namespace {
// 位置は左上が原点のpx
constexpr int screenWidth = 640;
constexpr int screenHeight = 480;

// 枠
constexpr int outerLeft = 32;
constexpr int outerTop = 320;
constexpr int outerWidth = 578;
constexpr int outerHeight = 152;
constexpr int innerLeft = 38;
constexpr int innerTop = 326;
constexpr int innerWidth = 566;
constexpr int innerHeight = 140;

// 顔
constexpr int faceCenterX = 106;
constexpr int faceTop = 350;
constexpr double faceScale = 200.0;

// 文
constexpr int textLeftWithFace = 176;
constexpr int textLeftWithoutFace = 60;
constexpr int textTop = 339;   // 本家の画面を測った値
constexpr int textRight = 580; // 折り返しの右端
constexpr int maxRows = 3;

// 中央が原点で上が正の座標への変換
constexpr int baseX(int x) { return x - screenWidth / 2; }
constexpr int baseY(int y) { return screenHeight / 2 - y; }

constexpr double lettersPerSecond = 30.0;

// 1x1の単色の画像
std::shared_ptr<ImageData> makeSolidImage(bool white) {
  SDL_Surface *surface = SDL_CreateSurface(1, 1, SDL_PIXELFORMAT_RGBA32);
  if (surface == nullptr) {
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                 "Teller::Talk: SDL_CreateSurface failed: %s", SDL_GetError());
    return nullptr;
  }
  const std::uint8_t level = white ? 255 : 0;
  SDL_FillSurfaceRect(surface, nullptr,
                      SDL_MapSurfaceRGBA(surface, level, level, level, 255));

  auto image = std::make_shared<ImageData>(std::filesystem::path(),
                                           std::filesystem::path(), nullptr);
  image->surface = surface;
  image->loadAttempted = true; // ファイルの読み込みなし
  return image;
}

std::unique_ptr<Image> makeRectangle(Layer &layer, bool white, int left,
                                     int top, int width, int height) {
  std::shared_ptr<ImageData> data = makeSolidImage(white);
  if (data == nullptr) {
    return nullptr;
  }
  auto image =
      std::make_unique<Image>(ImageAccess::make(layer, std::move(data)));
  image->setAnchor(Anchor::topLeft);
  image->setX(baseX(left));
  image->setY(baseY(top));
  image->setScaleX(width * 100.0); // 1x1の画像の百分率
  image->setScaleY(height * 100.0);
  return image;
}

void warnFontMissing() {
#ifndef NDEBUG
  static bool warned = false;
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Mod: setFont() is needed");
#endif
}

void warnTooManyRows() {
#ifndef NDEBUG
  static bool warned = false;
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::Talk: text needs %d rows or fewer", maxRows);
#endif
}

bool isBlank(char32_t letter) {
  return letter == U' ' || letter == U'\u3000' || letter == U'\n';
}
} // namespace

TalkBox::TalkBox(Layer &layer, Channel &channel)
    : layer_(layer), channel_(channel) {}

TalkBox::~TalkBox() = default;

void TalkBox::setFont(AssetPath path, Pixels size) {
  auto font = std::make_shared<Font>(layer_, path, size);
  font->setSpeed(LettersPerSecond(lettersPerSecond));
  font->setAnchor(Anchor::topLeft);
  font->setOutline(0);
  font->setAntialias(false);
  font_ = std::move(font);
}

void TalkBox::begin(const Talk *owner, const std::vector<TalkScreen> &screens) {
  owner_ = owner;
  screens_ = &screens;
  index_ = 0;

  // 描画順: 白 -> 黒 -> 顔 -> 文
  if (white_ == nullptr) {
    white_ = makeRectangle(layer_, true, outerLeft, outerTop, outerWidth,
                           outerHeight);
    black_ = makeRectangle(layer_, false, innerLeft, innerTop, innerWidth,
                           innerHeight);
  }
  if (white_ != nullptr) {
    white_->draw();
  }
  if (black_ != nullptr) {
    black_->draw();
  }
  showScreen(0);
  playVoiceForNewLetters(); // 1文字目
}

void TalkBox::close() {
  eraseScreen();
  if (white_ != nullptr) {
    white_->erase();
  }
  if (black_ != nullptr) {
    black_->erase();
  }
  textFont_.reset();
  owner_ = nullptr;
  screens_ = nullptr;
  speaker_ = nullptr;
}

void TalkBox::forget(const Speaker *speaker) {
  if (speaker_ != speaker) {
    return;
  }
  shownFace_ = nullptr; // 画像はSpeakerが破棄
  speaker_ = nullptr;
}

void TalkBox::eraseScreen() {
  if (shownFace_ != nullptr) {
    shownFace_->erase();
    shownFace_ = nullptr;
  }
  text_.reset();
  textId_ = -1;
  revealedBefore_ = 0;
}

void TalkBox::showScreen(std::size_t index) {
  eraseScreen();

  const TalkScreen &screen = (*screens_)[index];
  speaker_ = screen.speaker;
  SpeakerState *speaker =
      speaker_ == nullptr ? nullptr : &SpeakerAccess::stateOf(*speaker_);
  const bool hasFace = speaker != nullptr && speaker->face.has_value();

  if (hasFace) {
    Image &face = speaker->faceOn(layer_);
    face.setAnchor(Anchor::top);
    face.setScaleX(faceScale);
    face.setScaleY(faceScale);
    face.setX(baseX(faceCenterX));
    face.setY(baseY(faceTop));
    face.draw();
    shownFace_ = &face;
  }

  if (font_ == nullptr) {
    warnFontMissing();
    return;
  }
  textFont_ = font_;

  // 話者なしなら＊あり
  const int left = hasFace ? textLeftWithFace : textLeftWithoutFace;
  FontAccess::stateOf(*textFont_).grid =
      TextGrid{textRight - left, speaker == nullptr || speaker->asterisk};

  text_ = std::make_unique<Text>(*textFont_, screen.text);
  text_->setX(baseX(left));
  text_->setY(baseY(textTop));
  textId_ = text_->draw();
  if (textId_ < 0) { // 読み込み失敗(警告済み)
    text_.reset();
    return;
  }
  warnIfTooManyRows();
}

// 行数は基準線の数で判定
void TalkBox::warnIfTooManyRows() const {
  const TextState &text = TextAccess::stateOf(*text_);
  FontState &font = FontAccess::stateOf(*textFont_);
  const DrawnTextState &drawn = *text.drawn.at(textId_);

  const TextLayout *layout = layoutFor(text, font, currentLook(font),
                                       drawn.values, wrapWidthOf(drawn, font));
  if (layout == nullptr) {
    return;
  }
  std::set<double> baselines;
  for (const LetterPlace &place : layout->letters) {
    baselines.insert(place.y);
  }
  if (baselines.size() > static_cast<std::size_t>(maxRows)) {
    warnTooManyRows();
  }
}

bool TalkBox::isTextFinished() const {
  if (text_ == nullptr) {
    return true;
  }
  return TextAccess::stateOf(*text_).drawn.at(textId_)->finished;
}

// 1周期に1回まで(空白と改行は対象外)
void TalkBox::playVoiceForNewLetters() {
  if (text_ == nullptr) {
    return;
  }
  const TextState &text = TextAccess::stateOf(*text_);
  const DrawnTextState &drawn = *text.drawn.at(textId_);
  const TextScript &script = scriptFor(
      text, currentLook(FontAccess::stateOf(*textFont_)), drawn.values);

  const std::size_t revealed = std::min(drawn.revealed, script.letters.size());
  bool voiced = false;
  for (std::size_t index = revealedBefore_; index < revealed; ++index) {
    voiced = voiced || !isBlank(script.letters[index]);
  }
  revealedBefore_ = revealed;

  if (voiced && speaker_ != nullptr) {
    Audio &voice = SpeakerAccess::stateOf(*speaker_).audioOn(channel_);
    voice.stop();
    voice.play();
  }
}

void TalkBox::advance(const ButtonState &z, const ButtonState &x) {
  if (!isShowing()) {
    return;
  }

  // 一度に出た文字は無音
  if (x.click && !isTextFinished()) {
    (*text_)[textId_].skip();
    const TextState &text = TextAccess::stateOf(*text_);
    revealedBefore_ = text.drawn.at(textId_)->revealed;
    return;
  }

  if (z.click && isTextFinished()) {
    if (index_ + 1 >= screens_->size()) {
      close();
      return;
    }
    ++index_;
    showScreen(index_);
  }

  playVoiceForNewLetters();
}
} // namespace Teller::Internal
