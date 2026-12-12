#include <Teller/Input/Keyboard.hpp>

#include <Input/InputBus.hpp>
#include <Input/InputState.hpp>

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <vector>

// ボタンの番号は、SDL3のスキャンコードの後ろにSymbolの順で記号が続く
// 記号は、キーの通知が届くたびに実際に押しているキーとShiftから決め直す
namespace Teller::Internal
{
  namespace
  {
    enum class Symbol
    {
      exclamation,
      doubleQuote,
      hash,
      dollar,
      percent,
      ampersand,
      apostrophe,
      leftParen,
      rightParen,
      asterisk,
      plus,
      comma,
      minus,
      period,
      slash,
      colon,
      semicolon,
      lessThan,
      equals,
      greaterThan,
      question,
      at,
      leftBracket,
      backslash,
      rightBracket,
      caret,
      underscore,
      backquote,
      leftBrace,
      pipe,
      rightBrace,
      tilde,
      yen,
      count,
    };

    constexpr int symbolCount = static_cast<int>(Symbol::count);
    constexpr int buttonCount = SDL_SCANCODE_COUNT + symbolCount;

    constexpr int symbolButton(Symbol symbol)
    {
      return SDL_SCANCODE_COUNT + static_cast<int>(symbol);
    }

    // その記号を打つキーと、Shiftが要るか
    // keyがSDL_SCANCODE_UNKNOWNの記号は、その配列にない
    struct SymbolKey
    {
      SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
      bool shifted = false;
    };

    using SymbolKeys = std::array<SymbolKey, static_cast<std::size_t>(symbolCount)>;

    constexpr bool withShift = true;
    constexpr bool noShift = false;

    constexpr void assign(SymbolKeys& keys, Symbol symbol, SDL_Scancode key, bool shifted)
    {
      keys[static_cast<std::size_t>(symbol)] = SymbolKey{ key, shifted };
    }

    constexpr SymbolKeys makeUsKeys()
    {
      SymbolKeys keys{};
      assign(keys, Symbol::exclamation, SDL_SCANCODE_1, withShift);
      assign(keys, Symbol::doubleQuote, SDL_SCANCODE_APOSTROPHE, withShift);
      assign(keys, Symbol::hash, SDL_SCANCODE_3, withShift);
      assign(keys, Symbol::dollar, SDL_SCANCODE_4, withShift);
      assign(keys, Symbol::percent, SDL_SCANCODE_5, withShift);
      assign(keys, Symbol::ampersand, SDL_SCANCODE_7, withShift);
      assign(keys, Symbol::apostrophe, SDL_SCANCODE_APOSTROPHE, noShift);
      assign(keys, Symbol::leftParen, SDL_SCANCODE_9, withShift);
      assign(keys, Symbol::rightParen, SDL_SCANCODE_0, withShift);
      assign(keys, Symbol::asterisk, SDL_SCANCODE_8, withShift);
      assign(keys, Symbol::plus, SDL_SCANCODE_EQUALS, withShift);
      assign(keys, Symbol::comma, SDL_SCANCODE_COMMA, noShift);
      assign(keys, Symbol::minus, SDL_SCANCODE_MINUS, noShift);
      assign(keys, Symbol::period, SDL_SCANCODE_PERIOD, noShift);
      assign(keys, Symbol::slash, SDL_SCANCODE_SLASH, noShift);
      assign(keys, Symbol::colon, SDL_SCANCODE_SEMICOLON, withShift);
      assign(keys, Symbol::semicolon, SDL_SCANCODE_SEMICOLON, noShift);
      assign(keys, Symbol::lessThan, SDL_SCANCODE_COMMA, withShift);
      assign(keys, Symbol::equals, SDL_SCANCODE_EQUALS, noShift);
      assign(keys, Symbol::greaterThan, SDL_SCANCODE_PERIOD, withShift);
      assign(keys, Symbol::question, SDL_SCANCODE_SLASH, withShift);
      assign(keys, Symbol::at, SDL_SCANCODE_2, withShift);
      assign(keys, Symbol::leftBracket, SDL_SCANCODE_LEFTBRACKET, noShift);
      assign(keys, Symbol::backslash, SDL_SCANCODE_BACKSLASH, noShift);
      assign(keys, Symbol::rightBracket, SDL_SCANCODE_RIGHTBRACKET, noShift);
      assign(keys, Symbol::caret, SDL_SCANCODE_6, withShift);
      assign(keys, Symbol::underscore, SDL_SCANCODE_MINUS, withShift);
      assign(keys, Symbol::backquote, SDL_SCANCODE_GRAVE, noShift);
      assign(keys, Symbol::leftBrace, SDL_SCANCODE_LEFTBRACKET, withShift);
      assign(keys, Symbol::pipe, SDL_SCANCODE_BACKSLASH, withShift);
      assign(keys, Symbol::rightBrace, SDL_SCANCODE_RIGHTBRACKET, withShift);
      assign(keys, Symbol::tilde, SDL_SCANCODE_GRAVE, withShift);
      return keys;
    }

    // スキャンコードの名前はUS配列の刻印なので、JIS配列の刻印とは合わない
    // 「ろ」のキーはSDL_SCANCODE_INTERNATIONAL1、「¥」のキーはSDL_SCANCODE_INTERNATIONAL3で届く
    constexpr SymbolKeys makeJpKeys()
    {
      SymbolKeys keys{};
      assign(keys, Symbol::exclamation, SDL_SCANCODE_1, withShift);
      assign(keys, Symbol::doubleQuote, SDL_SCANCODE_2, withShift);
      assign(keys, Symbol::hash, SDL_SCANCODE_3, withShift);
      assign(keys, Symbol::dollar, SDL_SCANCODE_4, withShift);
      assign(keys, Symbol::percent, SDL_SCANCODE_5, withShift);
      assign(keys, Symbol::ampersand, SDL_SCANCODE_6, withShift);
      assign(keys, Symbol::apostrophe, SDL_SCANCODE_7, withShift);
      assign(keys, Symbol::leftParen, SDL_SCANCODE_8, withShift);
      assign(keys, Symbol::rightParen, SDL_SCANCODE_9, withShift);
      assign(keys, Symbol::asterisk, SDL_SCANCODE_APOSTROPHE, withShift);
      assign(keys, Symbol::plus, SDL_SCANCODE_SEMICOLON, withShift);
      assign(keys, Symbol::comma, SDL_SCANCODE_COMMA, noShift);
      assign(keys, Symbol::minus, SDL_SCANCODE_MINUS, noShift);
      assign(keys, Symbol::period, SDL_SCANCODE_PERIOD, noShift);
      assign(keys, Symbol::slash, SDL_SCANCODE_SLASH, noShift);
      assign(keys, Symbol::colon, SDL_SCANCODE_APOSTROPHE, noShift);
      assign(keys, Symbol::semicolon, SDL_SCANCODE_SEMICOLON, noShift);
      assign(keys, Symbol::lessThan, SDL_SCANCODE_COMMA, withShift);
      assign(keys, Symbol::equals, SDL_SCANCODE_MINUS, withShift);
      assign(keys, Symbol::greaterThan, SDL_SCANCODE_PERIOD, withShift);
      assign(keys, Symbol::question, SDL_SCANCODE_SLASH, withShift);
      assign(keys, Symbol::at, SDL_SCANCODE_LEFTBRACKET, noShift);
      assign(keys, Symbol::leftBracket, SDL_SCANCODE_RIGHTBRACKET, noShift);
      assign(keys, Symbol::backslash, SDL_SCANCODE_INTERNATIONAL1, noShift);
      assign(keys, Symbol::rightBracket, SDL_SCANCODE_BACKSLASH, noShift);
      assign(keys, Symbol::caret, SDL_SCANCODE_EQUALS, noShift);
      assign(keys, Symbol::underscore, SDL_SCANCODE_INTERNATIONAL1, withShift);
      assign(keys, Symbol::backquote, SDL_SCANCODE_LEFTBRACKET, withShift);
      assign(keys, Symbol::leftBrace, SDL_SCANCODE_RIGHTBRACKET, withShift);
      assign(keys, Symbol::pipe, SDL_SCANCODE_INTERNATIONAL3, withShift);
      assign(keys, Symbol::rightBrace, SDL_SCANCODE_BACKSLASH, withShift);
      assign(keys, Symbol::tilde, SDL_SCANCODE_EQUALS, withShift);
      assign(keys, Symbol::yen, SDL_SCANCODE_INTERNATIONAL3, noShift);
      return keys;
    }

    constexpr SymbolKeys usKeys = makeUsKeys();
    constexpr SymbolKeys jpKeys = makeJpKeys();

    const SymbolKeys& symbolKeys(Layout layout)
    {
      return layout == Layout::jp ? jpKeys : usKeys;
    }

    // layoutはKeyboardのメンバを指し、Keyboardは動かせないので場所が変わらない
    struct KeyboardLink
    {
      InputState* state;
      const Layout* layout;
    };

    // グローバルのKeyboardのデストラクタから呼ばれるので、破棄順に左右されないよう解放しない
    std::vector<KeyboardLink>& keyboards()
    {
      static auto* instance = new std::vector<KeyboardLink>;
      return *instance;
    }

    // commitLockKeys()で書き換える
    bool capsLockOn = false;

    void updateSymbols(InputState& state, Layout layout)
    {
      const auto heldByDevice = [&state](SDL_Scancode scancode)
      {
        return state.records[static_cast<std::size_t>(scancode)].heldByDevice;
      };
      const bool shift = heldByDevice(SDL_SCANCODE_LSHIFT) || heldByDevice(SDL_SCANCODE_RSHIFT);
      const SymbolKeys& keys = symbolKeys(layout);
      for (int symbol = 0; symbol < symbolCount; ++symbol)
      {
        const SymbolKey& key = keys[static_cast<std::size_t>(symbol)];
        const int button = symbolButton(static_cast<Symbol>(symbol));
        if (key.key != SDL_SCANCODE_UNKNOWN && key.shifted == shift && heldByDevice(key.key))
        {
          state.pressByDevice(button);
        }
        else
        {
          state.releaseByDevice(button);
        }
      }
    }
  }

  void receiveKey(const Window* window, SDL_Scancode scancode, bool down, bool forwarded)
  {
    if (scancode <= SDL_SCANCODE_UNKNOWN || scancode >= SDL_SCANCODE_COUNT)
    {
      return;
    }
    // JISキーボードの「半角/全角」はSDL_SCANCODE_GRAVEで届き、Windowsが離した通知を次に押すまで送らないので読まない
    // 文字を打つキー(USの`など)と見分けるため、OSの配列で文字を打たないときに限る
    if (scancode == SDL_SCANCODE_GRAVE && SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, true) == SDLK_UNKNOWN)
    {
      return;
    }
    for (const KeyboardLink& keyboard : keyboards())
    {
      if (keyboard.state->window != window)
      {
        continue;
      }
      if (down)
      {
        keyboard.state->pressByDevice(scancode, forwarded);
      }
      else
      {
        keyboard.state->releaseByDevice(scancode);
      }
      updateSymbols(*keyboard.state, *keyboard.layout);
    }
  }

  void commitLockKeys()
  {
    capsLockOn = (SDL_GetModState() & SDL_KMOD_CAPS) != 0;
  }
}

namespace Teller
{
  Keyboard::Keyboard(const Window& window, Layout layout)
    : Input(window, Internal::buttonCount)
    , layout_(layout)
  {
    Internal::keyboards().push_back({ &inputState(), &layout_ });
  }

  Keyboard::~Keyboard()
  {
    const Internal::InputState* state = &inputState();
    std::erase_if(Internal::keyboards(), [state](const Internal::KeyboardLink& link)
    {
      return link.state == state;
    });
  }

  void Keyboard::setLayout(Layout layout)
  {
    layout_ = layout;
    Internal::updateSymbols(inputState(), layout_);
  }

  Layout Keyboard::getLayout() const
  {
    return layout_;
  }

  bool Keyboard::isCapsLockOn() const
  {
    return Internal::capsLockOn;
  }

  bool Keyboard::isForwarded() const
  {
    return inputState().forwarded;
  }

#define TELLER_KEYBOARD_GETTER(name, button) \
  ButtonState Keyboard::get##name() const \
  { \
    return inputState().read(button); \
  }

#define TELLER_KEYBOARD_KEY(name, button) \
  TELLER_KEYBOARD_GETTER(name, button) \
  void Keyboard::set##name(Signal signal) \
  { \
    inputState().signalByProgram(button, signal); \
  }

  // セッターは記号のボタンにだけ判定を作り、記号を打つキーとShiftには作らない
#define TELLER_KEYBOARD_SYMBOL(name, symbol) \
  TELLER_KEYBOARD_KEY(name, Internal::symbolButton(Internal::Symbol::symbol))

  TELLER_KEYBOARD_KEY(A, SDL_SCANCODE_A)
  TELLER_KEYBOARD_KEY(B, SDL_SCANCODE_B)
  TELLER_KEYBOARD_KEY(C, SDL_SCANCODE_C)
  TELLER_KEYBOARD_KEY(D, SDL_SCANCODE_D)
  TELLER_KEYBOARD_KEY(E, SDL_SCANCODE_E)
  TELLER_KEYBOARD_KEY(F, SDL_SCANCODE_F)
  TELLER_KEYBOARD_KEY(G, SDL_SCANCODE_G)
  TELLER_KEYBOARD_KEY(H, SDL_SCANCODE_H)
  TELLER_KEYBOARD_KEY(I, SDL_SCANCODE_I)
  TELLER_KEYBOARD_KEY(J, SDL_SCANCODE_J)
  TELLER_KEYBOARD_KEY(K, SDL_SCANCODE_K)
  TELLER_KEYBOARD_KEY(L, SDL_SCANCODE_L)
  TELLER_KEYBOARD_KEY(M, SDL_SCANCODE_M)
  TELLER_KEYBOARD_KEY(N, SDL_SCANCODE_N)
  TELLER_KEYBOARD_KEY(O, SDL_SCANCODE_O)
  TELLER_KEYBOARD_KEY(P, SDL_SCANCODE_P)
  TELLER_KEYBOARD_KEY(Q, SDL_SCANCODE_Q)
  TELLER_KEYBOARD_KEY(R, SDL_SCANCODE_R)
  TELLER_KEYBOARD_KEY(S, SDL_SCANCODE_S)
  TELLER_KEYBOARD_KEY(T, SDL_SCANCODE_T)
  TELLER_KEYBOARD_KEY(U, SDL_SCANCODE_U)
  TELLER_KEYBOARD_KEY(V, SDL_SCANCODE_V)
  TELLER_KEYBOARD_KEY(W, SDL_SCANCODE_W)
  TELLER_KEYBOARD_KEY(X, SDL_SCANCODE_X)
  TELLER_KEYBOARD_KEY(Y, SDL_SCANCODE_Y)
  TELLER_KEYBOARD_KEY(Z, SDL_SCANCODE_Z)

  TELLER_KEYBOARD_KEY(0, SDL_SCANCODE_0)
  TELLER_KEYBOARD_KEY(1, SDL_SCANCODE_1)
  TELLER_KEYBOARD_KEY(2, SDL_SCANCODE_2)
  TELLER_KEYBOARD_KEY(3, SDL_SCANCODE_3)
  TELLER_KEYBOARD_KEY(4, SDL_SCANCODE_4)
  TELLER_KEYBOARD_KEY(5, SDL_SCANCODE_5)
  TELLER_KEYBOARD_KEY(6, SDL_SCANCODE_6)
  TELLER_KEYBOARD_KEY(7, SDL_SCANCODE_7)
  TELLER_KEYBOARD_KEY(8, SDL_SCANCODE_8)
  TELLER_KEYBOARD_KEY(9, SDL_SCANCODE_9)

  TELLER_KEYBOARD_KEY(F1, SDL_SCANCODE_F1)
  TELLER_KEYBOARD_KEY(F2, SDL_SCANCODE_F2)
  TELLER_KEYBOARD_KEY(F3, SDL_SCANCODE_F3)
  TELLER_KEYBOARD_KEY(F4, SDL_SCANCODE_F4)
  TELLER_KEYBOARD_KEY(F5, SDL_SCANCODE_F5)
  TELLER_KEYBOARD_KEY(F6, SDL_SCANCODE_F6)
  TELLER_KEYBOARD_KEY(F7, SDL_SCANCODE_F7)
  TELLER_KEYBOARD_KEY(F8, SDL_SCANCODE_F8)
  TELLER_KEYBOARD_KEY(F9, SDL_SCANCODE_F9)
  TELLER_KEYBOARD_KEY(F10, SDL_SCANCODE_F10)
  TELLER_KEYBOARD_KEY(F11, SDL_SCANCODE_F11)
  TELLER_KEYBOARD_KEY(F12, SDL_SCANCODE_F12)

  TELLER_KEYBOARD_KEY(Up, SDL_SCANCODE_UP)
  TELLER_KEYBOARD_KEY(Down, SDL_SCANCODE_DOWN)
  TELLER_KEYBOARD_KEY(Left, SDL_SCANCODE_LEFT)
  TELLER_KEYBOARD_KEY(Right, SDL_SCANCODE_RIGHT)

  TELLER_KEYBOARD_KEY(Enter, SDL_SCANCODE_RETURN)
  TELLER_KEYBOARD_KEY(Escape, SDL_SCANCODE_ESCAPE)
  TELLER_KEYBOARD_KEY(Space, SDL_SCANCODE_SPACE)
  TELLER_KEYBOARD_KEY(Tab, SDL_SCANCODE_TAB)
  TELLER_KEYBOARD_KEY(Backspace, SDL_SCANCODE_BACKSPACE)

  TELLER_KEYBOARD_KEY(LeftShift, SDL_SCANCODE_LSHIFT)
  TELLER_KEYBOARD_KEY(RightShift, SDL_SCANCODE_RSHIFT)
  TELLER_KEYBOARD_KEY(LeftCtrl, SDL_SCANCODE_LCTRL)
  TELLER_KEYBOARD_KEY(RightCtrl, SDL_SCANCODE_RCTRL)
  TELLER_KEYBOARD_KEY(LeftAlt, SDL_SCANCODE_LALT)
  TELLER_KEYBOARD_KEY(RightAlt, SDL_SCANCODE_RALT)

  TELLER_KEYBOARD_KEY(Insert, SDL_SCANCODE_INSERT)
  TELLER_KEYBOARD_KEY(Delete, SDL_SCANCODE_DELETE)
  TELLER_KEYBOARD_KEY(Home, SDL_SCANCODE_HOME)
  TELLER_KEYBOARD_KEY(End, SDL_SCANCODE_END)
  TELLER_KEYBOARD_KEY(PageUp, SDL_SCANCODE_PAGEUP)
  TELLER_KEYBOARD_KEY(PageDown, SDL_SCANCODE_PAGEDOWN)

  // SDL3はテンキーをNumLockの状態によらず同じスキャンコードで送る
  TELLER_KEYBOARD_KEY(Keypad0, SDL_SCANCODE_KP_0)
  TELLER_KEYBOARD_KEY(Keypad1, SDL_SCANCODE_KP_1)
  TELLER_KEYBOARD_KEY(Keypad2, SDL_SCANCODE_KP_2)
  TELLER_KEYBOARD_KEY(Keypad3, SDL_SCANCODE_KP_3)
  TELLER_KEYBOARD_KEY(Keypad4, SDL_SCANCODE_KP_4)
  TELLER_KEYBOARD_KEY(Keypad5, SDL_SCANCODE_KP_5)
  TELLER_KEYBOARD_KEY(Keypad6, SDL_SCANCODE_KP_6)
  TELLER_KEYBOARD_KEY(Keypad7, SDL_SCANCODE_KP_7)
  TELLER_KEYBOARD_KEY(Keypad8, SDL_SCANCODE_KP_8)
  TELLER_KEYBOARD_KEY(Keypad9, SDL_SCANCODE_KP_9)
  TELLER_KEYBOARD_KEY(KeypadPlus, SDL_SCANCODE_KP_PLUS)
  TELLER_KEYBOARD_KEY(KeypadMinus, SDL_SCANCODE_KP_MINUS)
  TELLER_KEYBOARD_KEY(KeypadMultiply, SDL_SCANCODE_KP_MULTIPLY)
  TELLER_KEYBOARD_KEY(KeypadDivide, SDL_SCANCODE_KP_DIVIDE)
  TELLER_KEYBOARD_KEY(KeypadPeriod, SDL_SCANCODE_KP_PERIOD)
  TELLER_KEYBOARD_KEY(KeypadEnter, SDL_SCANCODE_KP_ENTER)

  TELLER_KEYBOARD_GETTER(CapsLock, SDL_SCANCODE_CAPSLOCK)

  TELLER_KEYBOARD_SYMBOL(Exclamation, exclamation)
  TELLER_KEYBOARD_SYMBOL(DoubleQuote, doubleQuote)
  TELLER_KEYBOARD_SYMBOL(Hash, hash)
  TELLER_KEYBOARD_SYMBOL(Dollar, dollar)
  TELLER_KEYBOARD_SYMBOL(Percent, percent)
  TELLER_KEYBOARD_SYMBOL(Ampersand, ampersand)
  TELLER_KEYBOARD_SYMBOL(Apostrophe, apostrophe)
  TELLER_KEYBOARD_SYMBOL(LeftParen, leftParen)
  TELLER_KEYBOARD_SYMBOL(RightParen, rightParen)
  TELLER_KEYBOARD_SYMBOL(Asterisk, asterisk)
  TELLER_KEYBOARD_SYMBOL(Plus, plus)
  TELLER_KEYBOARD_SYMBOL(Comma, comma)
  TELLER_KEYBOARD_SYMBOL(Minus, minus)
  TELLER_KEYBOARD_SYMBOL(Period, period)
  TELLER_KEYBOARD_SYMBOL(Slash, slash)
  TELLER_KEYBOARD_SYMBOL(Colon, colon)
  TELLER_KEYBOARD_SYMBOL(Semicolon, semicolon)
  TELLER_KEYBOARD_SYMBOL(LessThan, lessThan)
  TELLER_KEYBOARD_SYMBOL(Equals, equals)
  TELLER_KEYBOARD_SYMBOL(GreaterThan, greaterThan)
  TELLER_KEYBOARD_SYMBOL(Question, question)
  TELLER_KEYBOARD_SYMBOL(At, at)
  TELLER_KEYBOARD_SYMBOL(LeftBracket, leftBracket)
  TELLER_KEYBOARD_SYMBOL(Backslash, backslash)
  TELLER_KEYBOARD_SYMBOL(RightBracket, rightBracket)
  TELLER_KEYBOARD_SYMBOL(Caret, caret)
  TELLER_KEYBOARD_SYMBOL(Underscore, underscore)
  TELLER_KEYBOARD_SYMBOL(Backquote, backquote)
  TELLER_KEYBOARD_SYMBOL(LeftBrace, leftBrace)
  TELLER_KEYBOARD_SYMBOL(Pipe, pipe)
  TELLER_KEYBOARD_SYMBOL(RightBrace, rightBrace)
  TELLER_KEYBOARD_SYMBOL(Tilde, tilde)
  TELLER_KEYBOARD_SYMBOL(Yen, yen)

#undef TELLER_KEYBOARD_SYMBOL
#undef TELLER_KEYBOARD_KEY
#undef TELLER_KEYBOARD_GETTER
}
