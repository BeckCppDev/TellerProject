#pragma once

#include <Teller/Input/ButtonState.hpp>
#include <Teller/Input/Input.hpp>

namespace Teller {
class Window;

// 記号の判定用の配列
// OSの設定はSystem::getKeyboardLayout()
enum class Layout {
  us,
  jp, // JIS配列
};

// 記号以外はUS配列の位置で判定
// フォーカス喪失時は全キー解放
class Keyboard : public Input {
public:
  explicit Keyboard(const Window &window, Layout layout = Layout::us);
  ~Keyboard() override;

  virtual void setLayout(Layout layout);
  [[nodiscard]] virtual Layout getLayout() const;

  [[nodiscard]] virtual ButtonState getA() const;
  [[nodiscard]] virtual ButtonState getB() const;
  [[nodiscard]] virtual ButtonState getC() const;
  [[nodiscard]] virtual ButtonState getD() const;
  [[nodiscard]] virtual ButtonState getE() const;
  [[nodiscard]] virtual ButtonState getF() const;
  [[nodiscard]] virtual ButtonState getG() const;
  [[nodiscard]] virtual ButtonState getH() const;
  [[nodiscard]] virtual ButtonState getI() const;
  [[nodiscard]] virtual ButtonState getJ() const;
  [[nodiscard]] virtual ButtonState getK() const;
  [[nodiscard]] virtual ButtonState getL() const;
  [[nodiscard]] virtual ButtonState getM() const;
  [[nodiscard]] virtual ButtonState getN() const;
  [[nodiscard]] virtual ButtonState getO() const;
  [[nodiscard]] virtual ButtonState getP() const;
  [[nodiscard]] virtual ButtonState getQ() const;
  [[nodiscard]] virtual ButtonState getR() const;
  [[nodiscard]] virtual ButtonState getS() const;
  [[nodiscard]] virtual ButtonState getT() const;
  [[nodiscard]] virtual ButtonState getU() const;
  [[nodiscard]] virtual ButtonState getV() const;
  [[nodiscard]] virtual ButtonState getW() const;
  [[nodiscard]] virtual ButtonState getX() const;
  [[nodiscard]] virtual ButtonState getY() const;
  [[nodiscard]] virtual ButtonState getZ() const;

  // テンキーは対象外
  [[nodiscard]] virtual ButtonState get0() const;
  [[nodiscard]] virtual ButtonState get1() const;
  [[nodiscard]] virtual ButtonState get2() const;
  [[nodiscard]] virtual ButtonState get3() const;
  [[nodiscard]] virtual ButtonState get4() const;
  [[nodiscard]] virtual ButtonState get5() const;
  [[nodiscard]] virtual ButtonState get6() const;
  [[nodiscard]] virtual ButtonState get7() const;
  [[nodiscard]] virtual ButtonState get8() const;
  [[nodiscard]] virtual ButtonState get9() const;

  [[nodiscard]] virtual ButtonState getF1() const;
  [[nodiscard]] virtual ButtonState getF2() const;
  [[nodiscard]] virtual ButtonState getF3() const;
  [[nodiscard]] virtual ButtonState getF4() const;
  [[nodiscard]] virtual ButtonState getF5() const;
  [[nodiscard]] virtual ButtonState getF6() const;
  [[nodiscard]] virtual ButtonState getF7() const;
  [[nodiscard]] virtual ButtonState getF8() const;
  [[nodiscard]] virtual ButtonState getF9() const;
  [[nodiscard]] virtual ButtonState getF10() const;
  [[nodiscard]] virtual ButtonState getF11() const;
  [[nodiscard]] virtual ButtonState getF12() const;

  [[nodiscard]] virtual ButtonState getUp() const;
  [[nodiscard]] virtual ButtonState getDown() const;
  [[nodiscard]] virtual ButtonState getLeft() const;
  [[nodiscard]] virtual ButtonState getRight() const;

  [[nodiscard]] virtual ButtonState getEnter() const; // テンキーは対象外
  [[nodiscard]] virtual ButtonState getEscape() const;
  [[nodiscard]] virtual ButtonState getSpace() const;
  [[nodiscard]] virtual ButtonState getTab() const;
  [[nodiscard]] virtual ButtonState getBackspace() const;

  [[nodiscard]] virtual ButtonState getLeftShift() const;
  [[nodiscard]] virtual ButtonState getRightShift() const;
  [[nodiscard]] virtual ButtonState getLeftCtrl() const;
  [[nodiscard]] virtual ButtonState getRightCtrl() const;
  [[nodiscard]] virtual ButtonState getLeftAlt() const;
  [[nodiscard]] virtual ButtonState getRightAlt() const;

  [[nodiscard]] virtual ButtonState getInsert() const;
  [[nodiscard]] virtual ButtonState getDelete() const;
  [[nodiscard]] virtual ButtonState getHome() const;
  [[nodiscard]] virtual ButtonState getEnd() const;
  [[nodiscard]] virtual ButtonState getPageUp() const;
  [[nodiscard]] virtual ButtonState getPageDown() const;

  // NumLockの状態は無関係
  [[nodiscard]] virtual ButtonState getKeypad0() const;
  [[nodiscard]] virtual ButtonState getKeypad1() const;
  [[nodiscard]] virtual ButtonState getKeypad2() const;
  [[nodiscard]] virtual ButtonState getKeypad3() const;
  [[nodiscard]] virtual ButtonState getKeypad4() const;
  [[nodiscard]] virtual ButtonState getKeypad5() const;
  [[nodiscard]] virtual ButtonState getKeypad6() const;
  [[nodiscard]] virtual ButtonState getKeypad7() const;
  [[nodiscard]] virtual ButtonState getKeypad8() const;
  [[nodiscard]] virtual ButtonState getKeypad9() const;
  [[nodiscard]] virtual ButtonState getKeypadPlus() const;
  [[nodiscard]] virtual ButtonState getKeypadMinus() const;
  [[nodiscard]] virtual ButtonState getKeypadMultiply() const;
  [[nodiscard]] virtual ButtonState getKeypadDivide() const;
  [[nodiscard]] virtual ButtonState getKeypadPeriod() const;
  [[nodiscard]] virtual ButtonState getKeypadEnter() const;

  [[nodiscard]] virtual ButtonState getCapsLock() const; // セッターなし

  // CapsLockのロック状態
  [[nodiscard]] virtual bool isCapsLockOn() const;

  // Logからの転送の有無
  [[nodiscard]] virtual bool isForwarded() const;

  // 記号はgetLayout()の配列とShiftで判定
  // セッターのShiftは対象外
  [[nodiscard]] virtual ButtonState getExclamation() const;
  [[nodiscard]] virtual ButtonState getDoubleQuote() const;
  [[nodiscard]] virtual ButtonState getHash() const;
  [[nodiscard]] virtual ButtonState getDollar() const;
  [[nodiscard]] virtual ButtonState getPercent() const;
  [[nodiscard]] virtual ButtonState getAmpersand() const;
  [[nodiscard]] virtual ButtonState getApostrophe() const;
  [[nodiscard]] virtual ButtonState getLeftParen() const;
  [[nodiscard]] virtual ButtonState getRightParen() const;
  [[nodiscard]] virtual ButtonState getAsterisk() const;
  [[nodiscard]] virtual ButtonState getPlus() const;
  [[nodiscard]] virtual ButtonState getComma() const;
  [[nodiscard]] virtual ButtonState getMinus() const;
  [[nodiscard]] virtual ButtonState getPeriod() const;
  [[nodiscard]] virtual ButtonState getSlash() const;
  [[nodiscard]] virtual ButtonState getColon() const;
  [[nodiscard]] virtual ButtonState getSemicolon() const;
  [[nodiscard]] virtual ButtonState getLessThan() const;
  [[nodiscard]] virtual ButtonState getEquals() const;
  [[nodiscard]] virtual ButtonState getGreaterThan() const;
  [[nodiscard]] virtual ButtonState getQuestion() const;
  [[nodiscard]] virtual ButtonState getAt() const;
  [[nodiscard]] virtual ButtonState getLeftBracket() const;
  [[nodiscard]] virtual ButtonState getBackslash() const;
  [[nodiscard]] virtual ButtonState getRightBracket() const;
  [[nodiscard]] virtual ButtonState getCaret() const;
  [[nodiscard]] virtual ButtonState getUnderscore() const;
  [[nodiscard]] virtual ButtonState getBackquote() const;
  [[nodiscard]] virtual ButtonState getLeftBrace() const;
  [[nodiscard]] virtual ButtonState getPipe() const;
  [[nodiscard]] virtual ButtonState getRightBrace() const;
  [[nodiscard]] virtual ButtonState getTilde() const;
  [[nodiscard]] virtual ButtonState getYen() const; // JIS配列のみ

  // 呼び出し中は押下扱い
  // 他のKeyboardには影響なし

  virtual void setA();
  virtual void setB();
  virtual void setC();
  virtual void setD();
  virtual void setE();
  virtual void setF();
  virtual void setG();
  virtual void setH();
  virtual void setI();
  virtual void setJ();
  virtual void setK();
  virtual void setL();
  virtual void setM();
  virtual void setN();
  virtual void setO();
  virtual void setP();
  virtual void setQ();
  virtual void setR();
  virtual void setS();
  virtual void setT();
  virtual void setU();
  virtual void setV();
  virtual void setW();
  virtual void setX();
  virtual void setY();
  virtual void setZ();

  virtual void set0();
  virtual void set1();
  virtual void set2();
  virtual void set3();
  virtual void set4();
  virtual void set5();
  virtual void set6();
  virtual void set7();
  virtual void set8();
  virtual void set9();

  virtual void setF1();
  virtual void setF2();
  virtual void setF3();
  virtual void setF4();
  virtual void setF5();
  virtual void setF6();
  virtual void setF7();
  virtual void setF8();
  virtual void setF9();
  virtual void setF10();
  virtual void setF11();
  virtual void setF12();

  virtual void setUp();
  virtual void setDown();
  virtual void setLeft();
  virtual void setRight();

  virtual void setEnter();
  virtual void setEscape();
  virtual void setSpace();
  virtual void setTab();
  virtual void setBackspace();

  virtual void setLeftShift();
  virtual void setRightShift();
  virtual void setLeftCtrl();
  virtual void setRightCtrl();
  virtual void setLeftAlt();
  virtual void setRightAlt();

  virtual void setInsert();
  virtual void setDelete();
  virtual void setHome();
  virtual void setEnd();
  virtual void setPageUp();
  virtual void setPageDown();

  virtual void setKeypad0();
  virtual void setKeypad1();
  virtual void setKeypad2();
  virtual void setKeypad3();
  virtual void setKeypad4();
  virtual void setKeypad5();
  virtual void setKeypad6();
  virtual void setKeypad7();
  virtual void setKeypad8();
  virtual void setKeypad9();
  virtual void setKeypadPlus();
  virtual void setKeypadMinus();
  virtual void setKeypadMultiply();
  virtual void setKeypadDivide();
  virtual void setKeypadPeriod();
  virtual void setKeypadEnter();

  virtual void setExclamation();
  virtual void setDoubleQuote();
  virtual void setHash();
  virtual void setDollar();
  virtual void setPercent();
  virtual void setAmpersand();
  virtual void setApostrophe();
  virtual void setLeftParen();
  virtual void setRightParen();
  virtual void setAsterisk();
  virtual void setPlus();
  virtual void setComma();
  virtual void setMinus();
  virtual void setPeriod();
  virtual void setSlash();
  virtual void setColon();
  virtual void setSemicolon();
  virtual void setLessThan();
  virtual void setEquals();
  virtual void setGreaterThan();
  virtual void setQuestion();
  virtual void setAt();
  virtual void setLeftBracket();
  virtual void setBackslash();
  virtual void setRightBracket();
  virtual void setCaret();
  virtual void setUnderscore();
  virtual void setBackquote();
  virtual void setLeftBrace();
  virtual void setPipe();
  virtual void setRightBrace();
  virtual void setTilde();
  virtual void setYen();

private:
  Layout layout_; // KeyboardLinkから参照
};
} // namespace Teller
