#pragma once

#include <Teller/Input/ButtonState.hpp>
#include <Teller/Input/Input.hpp>

namespace Teller
{
  class Window;

  // 記号のキーを読むときに使うキーボードの配列
  // OSの配列の設定は使わない
  // OSの配列に合わせるときは、System::getKeyboardLayout()が返す値を渡す
  enum class Layout
  {
    us,
    // JIS配列
    jp,
  };

  // つないだWindowで押されたキーを読む
  // フォーカスを失ったときに押されていたキーは離したものとして扱い、キーリピートは数えない
  // 記号のキーを除き、キーは文字ではなく位置で読み、US配列のキーボードでその名前が書かれた位置を指す
  class Keyboard : public Input
  {
  public:
    // windowの参照を保存するだけなので、windowはopen()の前でもよい
    explicit Keyboard(const Window& window, Layout layout = Layout::us);
    ~Keyboard() override;

    // 押している記号のキーは、次のLoopCtrl::update()から新しい配列で読む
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

    // テンキーは含まない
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

    // テンキーのEnterは含まない
    [[nodiscard]] virtual ButtonState getEnter() const;
    [[nodiscard]] virtual ButtonState getEscape() const;
    [[nodiscard]] virtual ButtonState getSpace() const;
    [[nodiscard]] virtual ButtonState getTab() const;
    [[nodiscard]] virtual ButtonState getBackspace() const;

    // 左右は別のキーとして読む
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

    // テンキーはNumLockのオンとオフによらず同じキーとして読む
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

    // セッターはない
    [[nodiscard]] virtual ButtonState getCapsLock() const;

    // OSでCapsLockのロックがかかっているか
    // LoopCtrl::update()で読み取り、次のLoopCtrl::update()まで変わらない
    [[nodiscard]] virtual bool isCapsLockOn() const;

    // Log::setForward(true)のLogから渡されたキーを、今の周期に押しているか離したか
    // LoopCtrl::update()で切り替わり、次のLoopCtrl::update()まで変わらない
    [[nodiscard]] virtual bool isForwarded() const;

    // 記号のキーは位置ではなく、getLayout()の配列でその記号を打つキーで読む
    // Shiftが要る記号はShiftを押しているときだけ、要らない記号はShiftを押していないときだけ反応する
    // 記号の判定には実際に押したキーとShiftだけを使い、セッターで押したShiftは使わない
    // JISキーボードの「半角/全角」は、US配列の`の位置にあるが、離した通知が届かないので読まない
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
    // 日本語配列だけにある
    [[nodiscard]] virtual ButtonState getYen() const;

    // 判定の作り方はSignalのとおり
    // Signal::normalでは、実際のキーとどちらか一方でも押していれば押されているとし、呼び続ける間はフォーカスを失ってもウインドウを閉じても押したまま
    // 呼んだKeyboardの中だけで有効
    // 判定を作るのは呼んだキーだけで、記号のセッターもShiftを押さない

    virtual void setA(Signal signal = Signal::normal);
    virtual void setB(Signal signal = Signal::normal);
    virtual void setC(Signal signal = Signal::normal);
    virtual void setD(Signal signal = Signal::normal);
    virtual void setE(Signal signal = Signal::normal);
    virtual void setF(Signal signal = Signal::normal);
    virtual void setG(Signal signal = Signal::normal);
    virtual void setH(Signal signal = Signal::normal);
    virtual void setI(Signal signal = Signal::normal);
    virtual void setJ(Signal signal = Signal::normal);
    virtual void setK(Signal signal = Signal::normal);
    virtual void setL(Signal signal = Signal::normal);
    virtual void setM(Signal signal = Signal::normal);
    virtual void setN(Signal signal = Signal::normal);
    virtual void setO(Signal signal = Signal::normal);
    virtual void setP(Signal signal = Signal::normal);
    virtual void setQ(Signal signal = Signal::normal);
    virtual void setR(Signal signal = Signal::normal);
    virtual void setS(Signal signal = Signal::normal);
    virtual void setT(Signal signal = Signal::normal);
    virtual void setU(Signal signal = Signal::normal);
    virtual void setV(Signal signal = Signal::normal);
    virtual void setW(Signal signal = Signal::normal);
    virtual void setX(Signal signal = Signal::normal);
    virtual void setY(Signal signal = Signal::normal);
    virtual void setZ(Signal signal = Signal::normal);

    virtual void set0(Signal signal = Signal::normal);
    virtual void set1(Signal signal = Signal::normal);
    virtual void set2(Signal signal = Signal::normal);
    virtual void set3(Signal signal = Signal::normal);
    virtual void set4(Signal signal = Signal::normal);
    virtual void set5(Signal signal = Signal::normal);
    virtual void set6(Signal signal = Signal::normal);
    virtual void set7(Signal signal = Signal::normal);
    virtual void set8(Signal signal = Signal::normal);
    virtual void set9(Signal signal = Signal::normal);

    virtual void setF1(Signal signal = Signal::normal);
    virtual void setF2(Signal signal = Signal::normal);
    virtual void setF3(Signal signal = Signal::normal);
    virtual void setF4(Signal signal = Signal::normal);
    virtual void setF5(Signal signal = Signal::normal);
    virtual void setF6(Signal signal = Signal::normal);
    virtual void setF7(Signal signal = Signal::normal);
    virtual void setF8(Signal signal = Signal::normal);
    virtual void setF9(Signal signal = Signal::normal);
    virtual void setF10(Signal signal = Signal::normal);
    virtual void setF11(Signal signal = Signal::normal);
    virtual void setF12(Signal signal = Signal::normal);

    virtual void setUp(Signal signal = Signal::normal);
    virtual void setDown(Signal signal = Signal::normal);
    virtual void setLeft(Signal signal = Signal::normal);
    virtual void setRight(Signal signal = Signal::normal);

    virtual void setEnter(Signal signal = Signal::normal);
    virtual void setEscape(Signal signal = Signal::normal);
    virtual void setSpace(Signal signal = Signal::normal);
    virtual void setTab(Signal signal = Signal::normal);
    virtual void setBackspace(Signal signal = Signal::normal);

    virtual void setLeftShift(Signal signal = Signal::normal);
    virtual void setRightShift(Signal signal = Signal::normal);
    virtual void setLeftCtrl(Signal signal = Signal::normal);
    virtual void setRightCtrl(Signal signal = Signal::normal);
    virtual void setLeftAlt(Signal signal = Signal::normal);
    virtual void setRightAlt(Signal signal = Signal::normal);

    virtual void setInsert(Signal signal = Signal::normal);
    virtual void setDelete(Signal signal = Signal::normal);
    virtual void setHome(Signal signal = Signal::normal);
    virtual void setEnd(Signal signal = Signal::normal);
    virtual void setPageUp(Signal signal = Signal::normal);
    virtual void setPageDown(Signal signal = Signal::normal);

    virtual void setKeypad0(Signal signal = Signal::normal);
    virtual void setKeypad1(Signal signal = Signal::normal);
    virtual void setKeypad2(Signal signal = Signal::normal);
    virtual void setKeypad3(Signal signal = Signal::normal);
    virtual void setKeypad4(Signal signal = Signal::normal);
    virtual void setKeypad5(Signal signal = Signal::normal);
    virtual void setKeypad6(Signal signal = Signal::normal);
    virtual void setKeypad7(Signal signal = Signal::normal);
    virtual void setKeypad8(Signal signal = Signal::normal);
    virtual void setKeypad9(Signal signal = Signal::normal);
    virtual void setKeypadPlus(Signal signal = Signal::normal);
    virtual void setKeypadMinus(Signal signal = Signal::normal);
    virtual void setKeypadMultiply(Signal signal = Signal::normal);
    virtual void setKeypadDivide(Signal signal = Signal::normal);
    virtual void setKeypadPeriod(Signal signal = Signal::normal);
    virtual void setKeypadEnter(Signal signal = Signal::normal);

    virtual void setExclamation(Signal signal = Signal::normal);
    virtual void setDoubleQuote(Signal signal = Signal::normal);
    virtual void setHash(Signal signal = Signal::normal);
    virtual void setDollar(Signal signal = Signal::normal);
    virtual void setPercent(Signal signal = Signal::normal);
    virtual void setAmpersand(Signal signal = Signal::normal);
    virtual void setApostrophe(Signal signal = Signal::normal);
    virtual void setLeftParen(Signal signal = Signal::normal);
    virtual void setRightParen(Signal signal = Signal::normal);
    virtual void setAsterisk(Signal signal = Signal::normal);
    virtual void setPlus(Signal signal = Signal::normal);
    virtual void setComma(Signal signal = Signal::normal);
    virtual void setMinus(Signal signal = Signal::normal);
    virtual void setPeriod(Signal signal = Signal::normal);
    virtual void setSlash(Signal signal = Signal::normal);
    virtual void setColon(Signal signal = Signal::normal);
    virtual void setSemicolon(Signal signal = Signal::normal);
    virtual void setLessThan(Signal signal = Signal::normal);
    virtual void setEquals(Signal signal = Signal::normal);
    virtual void setGreaterThan(Signal signal = Signal::normal);
    virtual void setQuestion(Signal signal = Signal::normal);
    virtual void setAt(Signal signal = Signal::normal);
    virtual void setLeftBracket(Signal signal = Signal::normal);
    virtual void setBackslash(Signal signal = Signal::normal);
    virtual void setRightBracket(Signal signal = Signal::normal);
    virtual void setCaret(Signal signal = Signal::normal);
    virtual void setUnderscore(Signal signal = Signal::normal);
    virtual void setBackquote(Signal signal = Signal::normal);
    virtual void setLeftBrace(Signal signal = Signal::normal);
    virtual void setPipe(Signal signal = Signal::normal);
    virtual void setRightBrace(Signal signal = Signal::normal);
    virtual void setTilde(Signal signal = Signal::normal);
    virtual void setYen(Signal signal = Signal::normal);

  private:
    // キーの通知を記号に変える処理が場所を覚えて読む
    Layout layout_;
  };
}
