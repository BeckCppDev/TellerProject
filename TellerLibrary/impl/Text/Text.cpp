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

namespace Teller::Internal
{
  namespace
  {
    // グローバルの文とWindowのデストラクタから呼ばれるので、破棄順に左右されないよう解放しない
    // 作った順に並ぶので、演出の乱数を引く順番も毎回同じになる
    std::vector<TextState*>& texts()
    {
      static auto* instance = new std::vector<TextState*>;
      return *instance;
    }

    // 演出のでたらめな値は、利用者のRandomizerの並びを進めないよう別の並びから取る
    Randomizer effectRandomizer;

    // 番号付きと番号なしの同じ名前の関数で共有し、理由ごとに1回だけ警告する
    struct Warned
    {
      bool invalidId = false;
      bool notFinite = false;
    };

    // resultは警告の文に入れる結果
    void warnInvalidId([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] int id, [[maybe_unused]] const char* result)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: %s() was given the number %d, which is not drawn now, so %s", function, id, result);
#endif
    }

    void warnNothingDrawn([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] const char* result)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: %s() without a number %s because nothing is drawn", function, result);
#endif
    }

    void warnNotFinite([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function, [[maybe_unused]] double value)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: %s() needs a finite number, but %g was given, so nothing is changed", function, value);
#endif
    }

    Transition::Handlers valueHandlers(double& value)
    {
      return {
        .read = [&value]
        {
          return value;
        },
        .apply = [&value](double applied)
        {
          value = applied;
        },
        .canSmooth = []
        {
          return true;
        },
      };
    }

    DrawnTextState* findDrawn(TextState& state, int id)
    {
      const auto found = state.drawn.find(id);
      return found == state.drawn.end() ? nullptr : found->second.get();
    }

    void eraseOne(TextState& state, std::map<int, std::unique_ptr<DrawnTextState>>::iterator found)
    {
      if (const std::shared_ptr<LayerState> layer = state.layerState.lock())
      {
        std::erase(layer->drawn, LayerItem(found->second.get()));
      }
      state.drawn.erase(found);
    }

    void eraseAll(TextState& state)
    {
      if (const std::shared_ptr<LayerState> layer = state.layerState.lock())
      {
        // 同じ層に並んでいる画像とほかの文は残す
        std::erase_if(layer->drawn, [&state](const LayerItem& item)
        {
          const DrawnTextState* const* text = std::get_if<DrawnTextState*>(&item);
          return text != nullptr && (*text)->owner == &state;
        });
      }
      state.drawn.clear();
    }

    Change noChange()
    {
      return Change(std::vector<Transition*>{}, 0.0);
    }

    struct PositionSetter
    {
      const char* name;
      Transition DrawnTextState::* transition;
      Warned warned;
    };

    PositionSetter xSetter{ "setX", &DrawnTextState::xTransition, {} };
    PositionSetter ySetter{ "setY", &DrawnTextState::yTransition, {} };

    // 番号を調べてから値を調べる
    Change changeOne(TextState& state, int id, PositionSetter& setter, double value)
    {
      DrawnTextState* drawn = findDrawn(state, id);
      if (drawn == nullptr)
      {
        warnInvalidId(setter.warned.invalidId, setter.name, id, "nothing is changed");
        return noChange();
      }
      if (!std::isfinite(value))
      {
        warnNotFinite(setter.warned.notFinite, setter.name, value);
        return noChange();
      }
      return Change(drawn->*setter.transition, value);
    }

    // これから出すものの位置と、出ている全てを変える
    Change changeAll(TextState& state, PositionSetter& setter, double value)
    {
      if (!std::isfinite(value))
      {
        warnNotFinite(setter.warned.notFinite, setter.name, value);
        return noChange();
      }
      std::vector<Transition*> transitions;
      transitions.reserve(state.drawn.size() + 1);
      transitions.push_back(&(state.base.*setter.transition));
      for (const auto& [id, drawn] : state.drawn)
      {
        transitions.push_back(&((*drawn).*setter.transition));
      }
      return Change(std::move(transitions), value);
    }

    // 文字送りと演出に使う、今のフォントの設定と出したものの{}の値で読んだ文字列
    // フォントが消えた後は、同じ値で最後に読んだものを使う
    const TextScript* currentScript(const TextState& text, const DrawnTextState& drawn)
    {
      if (const std::shared_ptr<FontState> font = text.fontState.lock())
      {
        return &scriptFor(text, currentLook(*font), drawn.values);
      }
      for (auto entry = text.layouts.rbegin(); entry != text.layouts.rend(); ++entry)
      {
        if ((*entry)->values == drawn.values)
        {
          return &(*entry)->script;
        }
      }
      return nullptr;
    }

    // フォントが消えた後は一度に全部出す
    double fontSpeedOf(const TextState& text)
    {
      const std::shared_ptr<FontState> font = text.fontState.lock();
      return font == nullptr ? 0.0 : font->speed;
    }

    // 文字送りを、処理の周期budgetFrames回分だけ進める
    // 待ちを過ぎた文字は全て出し、余った周期は次の文字の待ちに回す
    // 待ちはフォントの速さを毎回読み直して求めるので、途中で速さを変えるとまだ出していない文字から反映される
    void proceed(DrawnTextState& drawn, const TextScript& script, double fontSpeed, double budgetFrames)
    {
      const int fps = clockFps();
      while (!drawn.finished)
      {
        const bool atEnd = drawn.revealed >= script.letters.size();
        const TextDelay& delay = atEnd ? script.end : script.delays[drawn.revealed];
        const double cost = delayFrames(delay, fontSpeed, fps);
        const double available = drawn.spentFrames + budgetFrames;
        if (available < cost)
        {
          drawn.spentFrames = available;
          return;
        }
        budgetFrames = available - cost;
        drawn.spentFrames = 0.0;
        if (atEnd)
        {
          drawn.finished = true;
        }
        else
        {
          ++drawn.revealed;
        }
      }
    }

    // 処理の周期ごとに、震えと残像のでたらめなずれを引き直す
    // 演出のない文は乱数を進めない
    void shuffleEffects(DrawnTextState& drawn, const TextScript& script)
    {
      drawn.shakeOffsets.assign(script.letters.size() * 2, 0.0);
      int layers = 0;
      for (std::size_t index = 0; index < script.letters.size(); ++index)
      {
        if (script.letters[index] == U'\n')
        {
          continue;
        }
        const TextStyle& style = script.styles[index];
        if (style.shake > 0.0)
        {
          drawn.shakeOffsets[index * 2] = effectRandomizer.random(-style.shake, style.shake);
          drawn.shakeOffsets[index * 2 + 1] = effectRandomizer.random(-style.shake, style.shake);
        }
        layers = std::max(layers, style.afterimage.layers);
      }

      // 残像は1枚ごとに全ての文字を同じだけずらす
      drawn.afterimageOffsets.assign(static_cast<std::size_t>(layers) * 2, 0.0);
      for (double& offset : drawn.afterimageOffsets)
      {
        offset = effectRandomizer.random(-1.0, 1.0);
      }
    }

    void skipOne(const TextState& state, DrawnTextState& drawn)
    {
      if (const TextScript* script = currentScript(state, drawn))
      {
        drawn.revealed = script->letters.size();
      }
      drawn.spentFrames = 0.0;
      drawn.finished = true;
    }

    // draw()したときと同じく、待たずに出せる文字はすぐに出す
    void restartOne(const TextState& state, DrawnTextState& drawn)
    {
      drawn.revealed = 0;
      drawn.spentFrames = 0.0;
      drawn.finished = false;
      if (const TextScript* script = currentScript(state, drawn))
      {
        proceed(drawn, *script, fontSpeedOf(state), 0.0);
      }
    }

    // setValues()とsetValueAt()の警告
    // 番号付きと番号なしで共有し、理由ごとに1回だけ警告する
    struct ValueWarned
    {
      Warned common;

      // setValues()では値の数が合わないこと、setValueAt()では{}の番号が使えないこと
      bool wrongPlace = false;
    };

    ValueWarned setValuesWarned;
    ValueWarned setValueAtWarned;

    void warnNotFiniteValue([[maybe_unused]] bool& warned, [[maybe_unused]] const char* function)
    {
#ifndef NDEBUG
      if (warned)
      {
        return;
      }
      warned = true;
      SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: %s() needs finite numbers, so nothing is changed", function);
#endif
    }

    // 数が合わないとき、NaNと無限大があるときは、警告を出してfalseを返す
    // 値がないものはNaNか無限大
    bool acceptsValues(const TextState& state, std::span<const std::optional<std::string>> values)
    {
      if (values.size() != state.defaults.size())
      {
#ifndef NDEBUG
        if (!setValuesWarned.wrongPlace)
        {
          setValuesWarned.wrongPlace = true;
          SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: setValues() was given %zu values, but the text has %zu {}, so nothing is changed", values.size(), state.defaults.size());
        }
#endif
        return false;
      }
      const bool finite = std::ranges::all_of(values, [](const std::optional<std::string>& value)
      {
        return value.has_value();
      });
      if (!finite)
      {
        warnNotFiniteValue(setValuesWarned.common.notFinite, "setValues");
      }
      return finite;
    }

    // {}の番号が使えないとき、NaNと無限大のときは、警告を出してfalseを返す
    bool acceptsValueAt(const TextState& state, int index, const std::optional<std::string>& value)
    {
      if (index < 0 || static_cast<std::size_t>(index) >= state.defaults.size())
      {
#ifndef NDEBUG
        if (!setValueAtWarned.wrongPlace)
        {
          setValueAtWarned.wrongPlace = true;
          SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: setValueAt() was given the index %d, but the text has %zu {}, so nothing is changed", index, state.defaults.size());
        }
#endif
        return false;
      }
      if (!value.has_value())
      {
        warnNotFiniteValue(setValueAtWarned.common.notFinite, "setValueAt");
        return false;
      }
      return true;
    }

    // 変わったときだけ数え、その周期は文字を補間しない
    void replaceValue(DrawnTextState& drawn, std::size_t index, const std::string& value)
    {
      if (drawn.values[index] != value)
      {
        drawn.values[index] = value;
        ++drawn.valueChanges;
      }
    }

    void replaceValues(DrawnTextState& drawn, std::span<const std::optional<std::string>> values)
    {
      for (std::size_t index = 0; index < values.size(); ++index)
      {
        replaceValue(drawn, index, *values[index]);
      }
    }

    // fromが.smooth()で動いている途中なら、toも同じ時刻に目標へ着く
    void copyPlace(const DrawnTextState& from, DrawnTextState& to)
    {
      to.x = from.x;
      to.y = from.y;

      // follow()は値を写した後に呼ぶ
      to.xTransition.follow(from.xTransition);
      to.yTransition.follow(from.yTransition);
    }

    // まだ読んでいなければ{}の初期値を読み、これから出すものの値にする
    // 初期値は見た目によらないので、フォントの設定を使わずに1回だけ読む
    void resolveDefaults(TextState& state)
    {
      if (state.defaultsResolved)
      {
        return;
      }
      state.defaultsResolved = true;
      state.defaults = parseTextMarkup(state.markup, TextStyle{}).defaults;
      state.base.values = state.defaults;
    }

    // otherの{}の初期値と、これから出すものの位置と{}の値をstateへ写す
    void copyBase(const TextState& other, TextState& state)
    {
      state.defaultsResolved = other.defaultsResolved;
      state.defaults = other.defaults;
      state.base.values = other.base.values;
      copyPlace(other.base, state.base);
    }

    // 使えない番号は警告を出してnullptrを返す
    // warnedは呼び出し元の関数ごとに持たせ、resultは警告の文に入れる結果
    DrawnTextState* findOrWarn(TextState& state, int id, bool& warned, const char* function, const char* result)
    {
      DrawnTextState* drawn = findDrawn(state, id);
      if (drawn == nullptr)
      {
        warnInvalidId(warned, function, id, result);
      }
      return drawn;
    }
  }

  DrawnTextState::DrawnTextState(const TextState& owner, std::uint64_t sequence)
    : owner(&owner)
    , sequence(sequence)
    , xTransition(valueHandlers(x))
    , yTransition(valueHandlers(y))
  {
  }

  TextState::TextState(Font& font, std::string markup)
    : font(&font)
    , markup(std::move(markup))
    , base(*this, 0)
  {
    texts().push_back(this);
  }

  TextState::~TextState()
  {
    eraseAll(*this);
    std::erase(texts(), this);
  }

  void rememberTextLooks()
  {
    rememberFontLooks();
    for (TextState* text : texts())
    {
      const std::shared_ptr<FontState> font = text->fontState.lock();
      for (const auto& [id, drawn] : text->drawn)
      {
        drawn->previousX = drawn->x;
        drawn->previousY = drawn->y;
        if (font != nullptr)
        {
          drawn->previousWrapWidth = wrapWidthOf(*drawn, *font);
        }
        drawn->previousValueChanges = drawn->valueChanges;
        drawn->hasPrevious = true;
      }

      // 次の周期の補間で前の並べ方になる、今の設定で出しているものの値の分だけ残す
      if (font != nullptr)
      {
        const FontLook look = currentLook(*font);
        std::erase_if(text->layouts, [&look, text](const std::unique_ptr<TextLayoutEntry>& entry)
        {
          return entry->look != look || std::ranges::none_of(text->drawn, [&entry](const auto& drawn)
          {
            return drawn.second->values == entry->values;
          });
        });

        // 折り返す幅ごとの並べ方も、同じ値で出しているものが使っている幅の分だけ残す
        for (const std::unique_ptr<TextLayoutEntry>& entry : text->layouts)
        {
          std::erase_if(entry->layouts, [text, &entry](const auto& layout)
          {
            return std::ranges::none_of(text->drawn, [&layout, &entry](const auto& drawn)
            {
              return drawn.second->values == entry->values && drawn.second->previousWrapWidth == layout.first;
            });
          });
        }
      }
    }
    // 捨てた並べ方だけが使っていた文字の絵も捨てる
    releaseUnusedGlyphs();
  }

  void advanceTexts()
  {
    for (TextState* text : texts())
    {
      if (text->drawn.empty())
      {
        continue;
      }
      const double speed = fontSpeedOf(*text);
      for (const auto& [id, drawn] : text->drawn)
      {
        const TextScript* script = currentScript(*text, *drawn);
        if (script == nullptr)
        {
          continue;
        }
        proceed(*drawn, *script, speed, 1.0);
        shuffleEffects(*drawn, *script);
      }
    }
  }

  // to_charsはロケールに左右されない
  std::optional<std::string> numberText(long long value)
  {
    char buffer[24];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
  }

  std::optional<std::string> numberText(unsigned long long value)
  {
    char buffer[24];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
  }

  std::optional<std::string> numberText(float value)
  {
    if (!std::isfinite(value))
    {
      return std::nullopt;
    }
    // 指数を使わないと、一番大きい値でも一番0に近い値でも50文字ほどになる
    char buffer[80];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed);
    return std::string(buffer, result.ptr);
  }

  std::optional<std::string> numberText(double value)
  {
    if (!std::isfinite(value))
    {
      return std::nullopt;
    }
    // 指数を使わないと、一番大きい値でも一番0に近い値でも330文字ほどになる
    char buffer[400];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed);
    return std::string(buffer, result.ptr);
  }
}

namespace Teller
{
  DrawnText::DrawnText(Internal::TextState* state, int id) noexcept
    : state_(state)
    , id_(id)
  {
  }

  void DrawnText::erase()
  {
    const auto found = state_->drawn.find(id_);
    if (found == state_->drawn.end())
    {
      static bool warned = false;
      Internal::warnInvalidId(warned, "erase", id_, "nothing is changed");
      return;
    }
    Internal::eraseOne(*state_, found);
  }

  bool DrawnText::isDrawn() const
  {
    return state_->drawn.contains(id_);
  }

  double DrawnText::getX() const
  {
    static bool warned = false;
    const Internal::DrawnTextState* drawn = Internal::findOrWarn(*state_, id_, warned, "getX", "0 is returned");
    return drawn == nullptr ? 0.0 : drawn->x;
  }

  double DrawnText::getY() const
  {
    static bool warned = false;
    const Internal::DrawnTextState* drawn = Internal::findOrWarn(*state_, id_, warned, "getY", "0 is returned");
    return drawn == nullptr ? 0.0 : drawn->y;
  }

  Change DrawnText::setX(Pixels x)
  {
    return Internal::changeOne(*state_, id_, Internal::xSetter, x.value());
  }

  Change DrawnText::setY(Pixels y)
  {
    return Internal::changeOne(*state_, id_, Internal::ySetter, y.value());
  }

  bool DrawnText::isFinished() const
  {
    static bool warned = false;
    const Internal::DrawnTextState* drawn = Internal::findOrWarn(*state_, id_, warned, "isFinished", "false is returned");
    return drawn != nullptr && drawn->finished;
  }

  void DrawnText::skip()
  {
    static bool warned = false;
    if (Internal::DrawnTextState* drawn = Internal::findOrWarn(*state_, id_, warned, "skip", "nothing is changed"))
    {
      Internal::skipOne(*state_, *drawn);
    }
  }

  void DrawnText::restart()
  {
    static bool warned = false;
    if (Internal::DrawnTextState* drawn = Internal::findOrWarn(*state_, id_, warned, "restart", "nothing is changed"))
    {
      Internal::restartOne(*state_, *drawn);
    }
  }

  // 番号を調べてから値を調べる
  void DrawnText::setValueList(std::span<const std::optional<std::string>> values)
  {
    Internal::DrawnTextState* drawn = Internal::findOrWarn(*state_, id_, Internal::setValuesWarned.common.invalidId, "setValues", "nothing is changed");
    if (drawn != nullptr && Internal::acceptsValues(*state_, values))
    {
      Internal::replaceValues(*drawn, values);
    }
  }

  void DrawnText::setValueItem(int index, const std::optional<std::string>& value)
  {
    Internal::DrawnTextState* drawn = Internal::findOrWarn(*state_, id_, Internal::setValueAtWarned.common.invalidId, "setValueAt", "nothing is changed");
    if (drawn != nullptr && Internal::acceptsValueAt(*state_, index, value))
    {
      Internal::replaceValue(*drawn, static_cast<std::size_t>(index), *value);
    }
  }

  // グローバル変数の初期化から呼ばれるので、フォントの中身とファイルには触れない
  Text::Text(Font& font, std::string_view text)
    : state_(std::make_unique<Internal::TextState>(font, std::string(text)))
  {
  }

  Text::~Text() = default;

  Text::Text(const Text& other)
    : state_(std::make_unique<Internal::TextState>(*other.state_->font, other.state_->markup))
  {
    state_->fontResolved = other.state_->fontResolved;
    state_->fontState = other.state_->fontState;
    state_->layerState = other.state_->layerState;
    Internal::copyBase(*other.state_, *state_);
  }

  Text& Text::operator=(const Text& other)
  {
    if (this == &other)
    {
      return *this;
    }

    // std::vectorなどは、移動した後の元の変数にも代入する
    if (state_ == nullptr)
    {
      state_ = std::make_unique<Internal::TextState>(*other.state_->font, other.state_->markup);
    }
    else
    {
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

  // 出したものはヒープ上にあるので、層の一覧は書き換えなくてよい
  Text::Text(Text&& other) noexcept = default;

  Text& Text::operator=(Text&& other) noexcept
  {
    if (this == &other)
    {
      return *this;
    }

    // 代入される側が使った番号を、移した後に使い回さない
    const int nextId = state_ == nullptr ? 0 : state_->nextId;

    // 古い状態は出しているものごと消える
    state_ = std::move(other.state_);
    if (state_ != nullptr)
    {
      state_->nextId = (std::max)(state_->nextId, nextId);
    }
    return *this;
  }

  int Text::draw()
  {
    Internal::TextState& state = *state_;

    if (!state.fontResolved)
    {
      state.fontResolved = true;
      state.fontState = state.font->state_;
    }
    const std::shared_ptr<Internal::FontState> font = state.fontState.lock();
    if (font == nullptr)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: draw() failed because its Font was destroyed");
      }
#endif
      return -1;
    }

    if (!font->layerResolved)
    {
      font->layerResolved = true;
      font->layerState = font->layer->state_;
    }
    const std::shared_ptr<Internal::LayerState> layer = font->layerState.lock();
    if (layer == nullptr)
    {
#ifndef NDEBUG
      static bool warned = false;
      if (!warned)
      {
        warned = true;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Teller::Text: draw() failed because the Layer of its Font was destroyed");
      }
#endif
      return -1;
    }

    // 警告はloadFontFile()が1回だけ出す
    if (!Internal::loadFontFile(*font))
    {
      return -1;
    }
    state.layerState = layer;

    Internal::resolveDefaults(state);

    // 待たずに出せる文字(1文字目など)は、draw()した周期から出す
    auto drawn = std::make_unique<Internal::DrawnTextState>(state, Internal::nextDrawSequence());
    drawn->values = state.base.values;
    Internal::copyPlace(state.base, *drawn);
    const Internal::TextScript& script = Internal::scriptFor(state, Internal::currentLook(*font), drawn->values);
    Internal::proceed(*drawn, script, font->speed, 0.0);
    Internal::shuffleEffects(*drawn, script);

    layer->drawn.push_back(drawn.get());
    const int id = state.nextId++;
    state.drawn.emplace(id, std::move(drawn));
    return id;
  }

  void Text::erase()
  {
    Internal::eraseAll(*state_);
  }

  bool Text::isDrawn() const
  {
    return !state_->drawn.empty();
  }

  int Text::getNextId() const
  {
    return state_->nextId;
  }

  double Text::getX() const
  {
    return state_->base.x;
  }

  double Text::getY() const
  {
    return state_->base.y;
  }

  Change Text::setX(Pixels x)
  {
    return Internal::changeAll(*state_, Internal::xSetter, x.value());
  }

  Change Text::setY(Pixels y)
  {
    return Internal::changeAll(*state_, Internal::ySetter, y.value());
  }

  bool Text::isFinished() const
  {
    if (state_->drawn.empty())
    {
      static bool warned = false;
      Internal::warnNothingDrawn(warned, "isFinished", "returns false");
      return false;
    }
    return std::ranges::all_of(state_->drawn, [](const auto& entry)
    {
      return entry.second->finished;
    });
  }

  void Text::skip()
  {
    if (state_->drawn.empty())
    {
      static bool warned = false;
      Internal::warnNothingDrawn(warned, "skip", "does nothing");
      return;
    }
    for (const auto& [id, drawn] : state_->drawn)
    {
      Internal::skipOne(*state_, *drawn);
    }
  }

  void Text::restart()
  {
    if (state_->drawn.empty())
    {
      static bool warned = false;
      Internal::warnNothingDrawn(warned, "restart", "does nothing");
      return;
    }
    for (const auto& [id, drawn] : state_->drawn)
    {
      Internal::restartOne(*state_, *drawn);
    }
  }

  DrawnText Text::operator[](int id)
  {
    return DrawnText(state_.get(), id);
  }

  // {}の数を知るため、初期値をまだ読んでいなければここで読む
  void Text::setValueList(std::span<const std::optional<std::string>> values)
  {
    Internal::resolveDefaults(*state_);
    if (!Internal::acceptsValues(*state_, values))
    {
      return;
    }
    Internal::replaceValues(state_->base, values);
    for (const auto& [id, drawn] : state_->drawn)
    {
      Internal::replaceValues(*drawn, values);
    }
  }

  void Text::setValueItem(int index, const std::optional<std::string>& value)
  {
    Internal::resolveDefaults(*state_);
    if (!Internal::acceptsValueAt(*state_, index, value))
    {
      return;
    }
    Internal::replaceValue(state_->base, static_cast<std::size_t>(index), *value);
    for (const auto& [id, drawn] : state_->drawn)
    {
      Internal::replaceValue(*drawn, static_cast<std::size_t>(index), *value);
    }
  }
}
