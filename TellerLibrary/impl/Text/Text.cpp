#include <Teller/Graphics/Layer.hpp>
#include <Teller/Random/Randomizer.hpp>
#include <Teller/Text/Font.hpp>
#include <Teller/Text/Text.hpp>

#include <Graphics/LayerState.hpp>
#include <Loop/ClockInternal.hpp>
#include <Text/FontState.hpp>
#include <Text/TextState.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>

namespace Teller::Internal {
namespace {
// 破棄順対策
// 作成順(乱数の順序の固定)
std::vector<TextState *> &texts() {
  static auto *instance = new std::vector<TextState *>;
  return *instance;
}

// 演出専用(利用者の乱数と分離)
Randomizer effectRandomizer;

// 警告の重複防止
struct Warned {
  bool invalidId = false;
  bool notFinite = false;
};

void warnInvalidId([[maybe_unused]] bool &warned,
                   [[maybe_unused]] const char *function,
                   [[maybe_unused]] int id) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::Text: [%d].%s() is invalid", id, function);
#endif
}

void warnNothingDrawn([[maybe_unused]] bool &warned,
                      [[maybe_unused]] const char *function) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::Text: %s() has nothing drawn", function);
#endif
}

void warnNotFinite([[maybe_unused]] bool &warned,
                   [[maybe_unused]] const char *function,
                   [[maybe_unused]] double value) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: %s(%g) is invalid",
              function, value);
#endif
}

Transition::Handlers valueHandlers(double &value) {
  return {
      .read = [&value] { return value; },
      .apply = [&value](double applied) { value = applied; },
      .canSmooth = [] { return true; },
  };
}

DrawnTextState *findDrawn(TextState &state, int id) {
  const auto found = state.drawn.find(id);
  return found == state.drawn.end() ? nullptr : found->second.get();
}

void eraseOne(TextState &state,
              std::map<int, std::unique_ptr<DrawnTextState>>::iterator found) {
  if (const std::shared_ptr<LayerState> layer = state.layerState.lock()) {
    std::erase(layer->drawn, LayerItem(found->second.get()));
  }
  state.drawn.erase(found);
}

void eraseAll(TextState &state) {
  if (const std::shared_ptr<LayerState> layer = state.layerState.lock()) {
    std::erase_if(layer->drawn, [&state](const LayerItem &item) {
      const DrawnTextState *const *text = std::get_if<DrawnTextState *>(&item);
      return text != nullptr && (*text)->owner == &state;
    });
  }
  state.drawn.clear();
}

Change noChange() { return Change(std::vector<Transition *>{}, 0.0); }

struct PositionSetter {
  const char *name;
  Transition DrawnTextState::*transition;
  Warned warned;
};

PositionSetter xSetter{"setX", &DrawnTextState::xTransition, {}};
PositionSetter ySetter{"setY", &DrawnTextState::yTransition, {}};

Change changeOne(TextState &state, int id, PositionSetter &setter,
                 double value) {
  DrawnTextState *drawn = findDrawn(state, id);
  if (drawn == nullptr) {
    warnInvalidId(setter.warned.invalidId, setter.name, id);
    return noChange();
  }
  if (!std::isfinite(value)) {
    warnNotFinite(setter.warned.notFinite, setter.name, value);
    return noChange();
  }
  return Change(drawn->*setter.transition, value);
}

Change changeAll(TextState &state, PositionSetter &setter, double value) {
  if (!std::isfinite(value)) {
    warnNotFinite(setter.warned.notFinite, setter.name, value);
    return noChange();
  }
  std::vector<Transition *> transitions;
  transitions.reserve(state.drawn.size() + 1);
  transitions.push_back(&(state.base.*setter.transition));
  for (const auto &[id, drawn] : state.drawn) {
    transitions.push_back(&((*drawn).*setter.transition));
  }
  return Change(std::move(transitions), value);
}

// フォントの破棄後は最後の内容
const TextScript *currentScript(const TextState &text,
                                const DrawnTextState &drawn) {
  if (const std::shared_ptr<FontState> font = text.fontState.lock()) {
    return &scriptFor(text, currentLook(*font), drawn.values);
  }
  for (auto entry = text.layouts.rbegin(); entry != text.layouts.rend();
       ++entry) {
    if ((*entry)->values == drawn.values) {
      return &(*entry)->script;
    }
  }
  return nullptr;
}

double fontSpeedOf(const TextState &text) {
  const std::shared_ptr<FontState> font = text.fontState.lock();
  return font == nullptr ? 0.0 : font->speed; // フォントの破棄後は一括表示
}

// budgetFrames周期分の文字送り
void proceed(DrawnTextState &drawn, const TextScript &script, double fontSpeed,
             double budgetFrames) {
  const int fps = clockFps();
  while (!drawn.finished) {
    const bool atEnd = drawn.revealed >= script.letters.size();
    const TextDelay &delay = atEnd ? script.end : script.delays[drawn.revealed];
    const double cost = delayFrames(delay, fontSpeed, fps);
    const double available = drawn.spentFrames + budgetFrames;
    if (available < cost) {
      drawn.spentFrames = available;
      return;
    }
    budgetFrames = available - cost; // 余りは次の文字へ繰り越し
    drawn.spentFrames = 0.0;
    if (atEnd) {
      drawn.finished = true;
    } else {
      ++drawn.revealed;
    }
  }
}

// 演出のない文は乱数の消費なし
void shuffleEffects(DrawnTextState &drawn, const TextScript &script) {
  drawn.shakeOffsets.assign(script.letters.size() * 2, 0.0);
  int layers = 0;
  for (std::size_t index = 0; index < script.letters.size(); ++index) {
    if (script.letters[index] == U'\n') {
      continue;
    }
    const TextStyle &style = script.styles[index];
    if (style.shake > 0.0) {
      drawn.shakeOffsets[index * 2] =
          effectRandomizer.random(-style.shake, style.shake);
      drawn.shakeOffsets[index * 2 + 1] =
          effectRandomizer.random(-style.shake, style.shake);
    }
    layers = std::max(layers, style.afterimage.layers);
  }

  // 1枚ごとに全文字で共通
  drawn.afterimageOffsets.assign(static_cast<std::size_t>(layers) * 2, 0.0);
  for (double &offset : drawn.afterimageOffsets) {
    offset = effectRandomizer.random(-1.0, 1.0);
  }
}

void skipOne(const TextState &state, DrawnTextState &drawn) {
  if (const TextScript *script = currentScript(state, drawn)) {
    drawn.revealed = script->letters.size();
  }
  drawn.spentFrames = 0.0;
  drawn.finished = true;
}

void restartOne(const TextState &state, DrawnTextState &drawn) {
  drawn.revealed = 0;
  drawn.spentFrames = 0.0;
  drawn.finished = false;
  if (const TextScript *script = currentScript(state, drawn)) {
    proceed(drawn, *script, fontSpeedOf(state), 0.0); // 待ちのない文字の表示
  }
}

struct ValueWarned {
  Warned common;
  bool wrongPlace = false; // 個数か番号の不一致
};

ValueWarned setValuesWarned;
ValueWarned setValueAtWarned;

void warnNotFiniteValue([[maybe_unused]] bool &warned,
                        [[maybe_unused]] const char *function) {
#ifndef NDEBUG
  if (warned) {
    return;
  }
  warned = true;
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
              "Teller::Text: %s() needs finite numbers", function);
#endif
}

// nulloptはNaNか無限大
bool acceptsValues(const TextState &state,
                   std::span<const std::optional<std::string>> values) {
  if (values.size() != state.defaults.size()) {
#ifndef NDEBUG
    if (!setValuesWarned.wrongPlace) {
      setValuesWarned.wrongPlace = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                  "Teller::Text: setValues() needs %zu values",
                  state.defaults.size());
    }
#endif
    return false;
  }
  const bool finite =
      std::ranges::all_of(values, [](const std::optional<std::string> &value) {
        return value.has_value();
      });
  if (!finite) {
    warnNotFiniteValue(setValuesWarned.common.notFinite, "setValues");
  }
  return finite;
}

bool acceptsValueAt(const TextState &state, int index,
                    const std::optional<std::string> &value) {
  if (index < 0 || static_cast<std::size_t>(index) >= state.defaults.size()) {
#ifndef NDEBUG
    if (!setValueAtWarned.wrongPlace) {
      setValueAtWarned.wrongPlace = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                  "Teller::Text: setValueAt(%d) has no {}", index);
    }
#endif
    return false;
  }
  if (!value.has_value()) {
    warnNotFiniteValue(setValueAtWarned.common.notFinite, "setValueAt");
    return false;
  }
  return true;
}

void replaceValue(DrawnTextState &drawn, std::size_t index,
                  const std::string &value) {
  if (drawn.values[index] != value) {
    drawn.values[index] = value;
    ++drawn.valueChanges; // この周期は補間なし
  }
}

void replaceValues(DrawnTextState &drawn,
                   std::span<const std::optional<std::string>> values) {
  for (std::size_t index = 0; index < values.size(); ++index) {
    replaceValue(drawn, index, *values[index]);
  }
}

// .smooth()の途中経過も対象
void copyPlace(const DrawnTextState &from, DrawnTextState &to) {
  to.x = from.x;
  to.y = from.y;

  // 値のコピー後に限る
  to.xTransition.follow(from.xTransition);
  to.yTransition.follow(from.yTransition);
}

// 初回のみ
void resolveDefaults(TextState &state) {
  if (state.defaultsResolved) {
    return;
  }
  state.defaultsResolved = true;
  state.defaults = parseTextMarkup(state.markup, TextStyle{}).defaults;
  state.base.values = state.defaults;
}

void copyBase(const TextState &other, TextState &state) {
  state.defaultsResolved = other.defaultsResolved;
  state.defaults = other.defaults;
  state.base.values = other.base.values;
  copyPlace(other.base, state.base);
}

DrawnTextState *findOrWarn(TextState &state, int id, bool &warned,
                           const char *function) {
  DrawnTextState *drawn = findDrawn(state, id);
  if (drawn == nullptr) {
    warnInvalidId(warned, function, id);
  }
  return drawn;
}
} // namespace

DrawnTextState::DrawnTextState(const TextState &owner, std::uint64_t sequence)
    : owner(&owner), sequence(sequence), xTransition(valueHandlers(x)),
      yTransition(valueHandlers(y)) {}

TextState::TextState(Font &font, std::string markup)
    : font(&font), markup(std::move(markup)), base(*this, 0) {
  texts().push_back(this);
}

TextState::~TextState() {
  eraseAll(*this);
  std::erase(texts(), this);
}

void rememberTextLooks() {
  rememberFontLooks();
  for (TextState *text : texts()) {
    const std::shared_ptr<FontState> font = text->fontState.lock();
    for (const auto &[id, drawn] : text->drawn) {
      drawn->previousX = drawn->x;
      drawn->previousY = drawn->y;
      if (font != nullptr) {
        drawn->previousWrapWidth = wrapWidthOf(*drawn, *font);
      }
      drawn->previousValueChanges = drawn->valueChanges;
      drawn->hasPrevious = true;
    }

    // 次の周期の補間用のみ保持
    if (font != nullptr) {
      const FontLook look = currentLook(*font);
      std::erase_if(
          text->layouts,
          [&look, text](const std::unique_ptr<TextLayoutEntry> &entry) {
            return entry->look != look ||
                   std::ranges::none_of(
                       text->drawn, [&entry](const auto &drawn) {
                         return drawn.second->values == entry->values;
                       });
          });

      // 使用中の折り返し幅のみ保持
      for (const std::unique_ptr<TextLayoutEntry> &entry : text->layouts) {
        std::erase_if(entry->layouts, [text, &entry](const auto &layout) {
          return std::ranges::none_of(
              text->drawn, [&layout, &entry](const auto &drawn) {
                return drawn.second->values == entry->values &&
                       drawn.second->previousWrapWidth == layout.first;
              });
        });
      }
    }
  }
  releaseUnusedGlyphs(); // 配置の破棄後に限る
}

void advanceTexts() {
  for (TextState *text : texts()) {
    if (text->drawn.empty()) {
      continue;
    }
    const double speed = fontSpeedOf(*text);
    for (const auto &[id, drawn] : text->drawn) {
      const TextScript *script = currentScript(*text, *drawn);
      if (script == nullptr) {
        continue;
      }
      proceed(*drawn, *script, speed, 1.0);
      shuffleEffects(*drawn, *script);
    }
  }
}

// ロケール対策
std::optional<std::string> numberText(long long value) {
  char buffer[24];
  const std::to_chars_result result =
      std::to_chars(buffer, buffer + sizeof(buffer), value);
  return std::string(buffer, result.ptr);
}

std::optional<std::string> numberText(unsigned long long value) {
  char buffer[24];
  const std::to_chars_result result =
      std::to_chars(buffer, buffer + sizeof(buffer), value);
  return std::string(buffer, result.ptr);
}

std::optional<std::string> numberText(float value) {
  if (!std::isfinite(value)) {
    return std::nullopt;
  }
  char buffer[80]; // 最大約50文字
  const std::to_chars_result result = std::to_chars(
      buffer, buffer + sizeof(buffer), value, std::chars_format::fixed);
  return std::string(buffer, result.ptr);
}

std::optional<std::string> numberText(double value) {
  if (!std::isfinite(value)) {
    return std::nullopt;
  }
  char buffer[400]; // 最大約330文字
  const std::to_chars_result result = std::to_chars(
      buffer, buffer + sizeof(buffer), value, std::chars_format::fixed);
  return std::string(buffer, result.ptr);
}

std::optional<std::string> numberText(double value, int digits) {
  if (!std::isfinite(value)) {
    return std::nullopt;
  }

  constexpr int maxDigits = 20;
  if (digits < 0 || digits > maxDigits) {
#ifndef NDEBUG
    static bool warned = false;
    if (!warned) {
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                  "Teller::Text: digits %d needs 0 to %d", digits, maxDigits);
    }
#endif
    digits = std::clamp(digits, 0, maxDigits);
  }

  char buffer[400]; // 最大約330文字
  const std::to_chars_result result = std::to_chars(
      buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, digits);
  std::string text(buffer, result.ptr);
  // -0.0の表示の防止
  if (text.find_first_not_of("-0.") == std::string::npos && text[0] == '-') {
    text.erase(0, 1);
  }
  return text;
}
} // namespace Teller::Internal

namespace Teller {
DrawnText::DrawnText(Internal::TextState *state, int id) noexcept
    : state_(state), id_(id) {}

void DrawnText::erase() {
  const auto found = state_->drawn.find(id_);
  if (found == state_->drawn.end()) {
    static bool warned = false;
    Internal::warnInvalidId(warned, "erase", id_);
    return;
  }
  Internal::eraseOne(*state_, found);
}

bool DrawnText::isDrawn() const { return state_->drawn.contains(id_); }

double DrawnText::getX() const {
  static bool warned = false;
  const Internal::DrawnTextState *drawn =
      Internal::findOrWarn(*state_, id_, warned, "getX");
  return drawn == nullptr ? 0.0 : drawn->x;
}

double DrawnText::getY() const {
  static bool warned = false;
  const Internal::DrawnTextState *drawn =
      Internal::findOrWarn(*state_, id_, warned, "getY");
  return drawn == nullptr ? 0.0 : drawn->y;
}

Change DrawnText::setX(Pixels x) {
  return Internal::changeOne(*state_, id_, Internal::xSetter, x.value());
}

Change DrawnText::setY(Pixels y) {
  return Internal::changeOne(*state_, id_, Internal::ySetter, y.value());
}

bool DrawnText::isFinished() const {
  static bool warned = false;
  const Internal::DrawnTextState *drawn =
      Internal::findOrWarn(*state_, id_, warned, "isFinished");
  return drawn != nullptr && drawn->finished;
}

void DrawnText::skip() {
  static bool warned = false;
  if (Internal::DrawnTextState *drawn =
          Internal::findOrWarn(*state_, id_, warned, "skip")) {
    Internal::skipOne(*state_, *drawn);
  }
}

void DrawnText::restart() {
  static bool warned = false;
  if (Internal::DrawnTextState *drawn =
          Internal::findOrWarn(*state_, id_, warned, "restart")) {
    Internal::restartOne(*state_, *drawn);
  }
}

void DrawnText::setValueList(
    std::span<const std::optional<std::string>> values) {
  Internal::DrawnTextState *drawn = Internal::findOrWarn(
      *state_, id_, Internal::setValuesWarned.common.invalidId, "setValues");
  if (drawn != nullptr && Internal::acceptsValues(*state_, values)) {
    Internal::replaceValues(*drawn, values);
  }
}

void DrawnText::setValueItem(int index,
                             const std::optional<std::string> &value) {
  Internal::DrawnTextState *drawn = Internal::findOrWarn(
      *state_, id_, Internal::setValueAtWarned.common.invalidId, "setValueAt");
  if (drawn != nullptr && Internal::acceptsValueAt(*state_, index, value)) {
    Internal::replaceValue(*drawn, static_cast<std::size_t>(index), *value);
  }
}

// fontとファイルの参照禁止(初期化順対策)
Text::Text(Font &font, std::string_view text)
    : state_(std::make_unique<Internal::TextState>(font, std::string(text))) {}

Text::~Text() = default;

Text::Text(const Text &other)
    : state_(std::make_unique<Internal::TextState>(*other.state_->font,
                                                   other.state_->markup)) {
  state_->fontResolved = other.state_->fontResolved;
  state_->fontState = other.state_->fontState;
  state_->layerState = other.state_->layerState;
  Internal::copyBase(*other.state_, *state_);
}

Text &Text::operator=(const Text &other) {
  if (this == &other) {
    return *this;
  }

  if (state_ == nullptr) { // 移動後の代入
    state_ = std::make_unique<Internal::TextState>(*other.state_->font,
                                                   other.state_->markup);
  } else {
    Internal::eraseAll(*state_);
    state_->font = other.state_->font;
    state_->markup = other.state_->markup;
    state_->layouts.clear();
  }
  state_->fontResolved = other.state_->fontResolved;
  state_->fontState = other.state_->fontState;
  state_->layerState = other.state_->layerState;
  Internal::copyBase(*other.state_, *state_);
  return *this;
}

Text::Text(Text &&other) noexcept = default;

Text &Text::operator=(Text &&other) noexcept {
  if (this == &other) {
    return *this;
  }

  // 番号の重複防止
  const int nextId = state_ == nullptr ? 0 : state_->nextId;
  state_ = std::move(other.state_); // 描画中の文も破棄
  if (state_ != nullptr) {
    state_->nextId = (std::max)(state_->nextId, nextId);
  }
  return *this;
}

int Text::draw() {
  Internal::TextState &state = *state_;

  if (!state.fontResolved) {
    state.fontResolved = true;
    state.fontState = state.font->state_;
  }
  const std::shared_ptr<Internal::FontState> font = state.fontState.lock();
  if (font == nullptr) {
#ifndef NDEBUG
    static bool warned = false;
    if (!warned) {
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                  "Teller::Text: draw() has no Font");
    }
#endif
    return -1;
  }

  if (!font->layerResolved) {
    font->layerResolved = true;
    font->layerState = font->layer->state_;
  }
  const std::shared_ptr<Internal::LayerState> layer = font->layerState.lock();
  if (layer == nullptr) {
#ifndef NDEBUG
    static bool warned = false;
    if (!warned) {
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                  "Teller::Text: draw() has no Layer");
    }
#endif
    return -1;
  }

  if (!Internal::loadFontFile(*font)) { // 警告は関数内で出力
    return -1;
  }
  state.layerState = layer;

  Internal::resolveDefaults(state);

  auto drawn = std::make_unique<Internal::DrawnTextState>(
      state, Internal::nextDrawSequence());
  drawn->values = state.base.values;
  Internal::copyPlace(state.base, *drawn);
  const Internal::TextScript &script =
      Internal::scriptFor(state, Internal::currentLook(*font), drawn->values);
  // 待ちのない文字の表示
  Internal::proceed(*drawn, script, font->speed, 0.0);
  Internal::shuffleEffects(*drawn, script);

  layer->drawn.push_back(drawn.get());
  const int id = state.nextId++;
  state.drawn.emplace(id, std::move(drawn));
  return id;
}

void Text::erase() { Internal::eraseAll(*state_); }

bool Text::isDrawn() const { return !state_->drawn.empty(); }

int Text::getNextId() const { return state_->nextId; }

double Text::getX() const { return state_->base.x; }

double Text::getY() const { return state_->base.y; }

Change Text::setX(Pixels x) {
  return Internal::changeAll(*state_, Internal::xSetter, x.value());
}

Change Text::setY(Pixels y) {
  return Internal::changeAll(*state_, Internal::ySetter, y.value());
}

bool Text::isFinished() const {
  if (state_->drawn.empty()) {
    static bool warned = false;
    Internal::warnNothingDrawn(warned, "isFinished");
    return false;
  }
  return std::ranges::all_of(
      state_->drawn, [](const auto &entry) { return entry.second->finished; });
}

void Text::skip() {
  if (state_->drawn.empty()) {
    static bool warned = false;
    Internal::warnNothingDrawn(warned, "skip");
    return;
  }
  for (const auto &[id, drawn] : state_->drawn) {
    Internal::skipOne(*state_, *drawn);
  }
}

void Text::restart() {
  if (state_->drawn.empty()) {
    static bool warned = false;
    Internal::warnNothingDrawn(warned, "restart");
    return;
  }
  for (const auto &[id, drawn] : state_->drawn) {
    Internal::restartOne(*state_, *drawn);
  }
}

DrawnText Text::operator[](int id) { return DrawnText(state_.get(), id); }

void Text::setValueList(std::span<const std::optional<std::string>> values) {
  Internal::resolveDefaults(*state_); // {}の個数の確認用
  if (!Internal::acceptsValues(*state_, values)) {
    return;
  }
  Internal::replaceValues(state_->base, values);
  for (const auto &[id, drawn] : state_->drawn) {
    Internal::replaceValues(*drawn, values);
  }
}

void Text::setValueItem(int index, const std::optional<std::string> &value) {
  Internal::resolveDefaults(*state_);
  if (!Internal::acceptsValueAt(*state_, index, value)) {
    return;
  }
  Internal::replaceValue(state_->base, static_cast<std::size_t>(index), *value);
  for (const auto &[id, drawn] : state_->drawn) {
    Internal::replaceValue(*drawn, static_cast<std::size_t>(index), *value);
  }
}
} // namespace Teller
