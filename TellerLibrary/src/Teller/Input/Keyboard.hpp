#pragma once

#include <Teller/Input/ButtonState.hpp>
#include <Teller/Input/Input.hpp>

namespace Teller
{
  class Window;

  // つないだWindowで押されたキーを読む
  // フォーカスを失ったときに押されていたキーは離したものとして扱い、キーリピートは数えない
  // キーは文字ではなく位置で読み、US配列のキーボードでその名前が書かれた位置を指す
  class Keyboard : public Input
  {
  public:
    // windowの参照を保存するだけなので、windowはopen()の前でもよい
    explicit Keyboard(const Window& window);
    ~Keyboard() override;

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

    // trueで押した状態に、falseで離した状態にする
    // 次のLoopCtrl::update()で、実際にキーを押したときと同じくclick、press、release、toggleが決まる
    // 実際のキーとどちらか一方でも押していれば押されているとする
    // falseを渡すまで、フォーカスを失ってもウインドウを閉じても押したまま
    // 呼んだKeyboardの中だけで有効

    virtual void setA(bool pressed);
    virtual void setB(bool pressed);
    virtual void setC(bool pressed);
    virtual void setD(bool pressed);
    virtual void setE(bool pressed);
    virtual void setF(bool pressed);
    virtual void setG(bool pressed);
    virtual void setH(bool pressed);
    virtual void setI(bool pressed);
    virtual void setJ(bool pressed);
    virtual void setK(bool pressed);
    virtual void setL(bool pressed);
    virtual void setM(bool pressed);
    virtual void setN(bool pressed);
    virtual void setO(bool pressed);
    virtual void setP(bool pressed);
    virtual void setQ(bool pressed);
    virtual void setR(bool pressed);
    virtual void setS(bool pressed);
    virtual void setT(bool pressed);
    virtual void setU(bool pressed);
    virtual void setV(bool pressed);
    virtual void setW(bool pressed);
    virtual void setX(bool pressed);
    virtual void setY(bool pressed);
    virtual void setZ(bool pressed);

    virtual void set0(bool pressed);
    virtual void set1(bool pressed);
    virtual void set2(bool pressed);
    virtual void set3(bool pressed);
    virtual void set4(bool pressed);
    virtual void set5(bool pressed);
    virtual void set6(bool pressed);
    virtual void set7(bool pressed);
    virtual void set8(bool pressed);
    virtual void set9(bool pressed);

    virtual void setF1(bool pressed);
    virtual void setF2(bool pressed);
    virtual void setF3(bool pressed);
    virtual void setF4(bool pressed);
    virtual void setF5(bool pressed);
    virtual void setF6(bool pressed);
    virtual void setF7(bool pressed);
    virtual void setF8(bool pressed);
    virtual void setF9(bool pressed);
    virtual void setF10(bool pressed);
    virtual void setF11(bool pressed);
    virtual void setF12(bool pressed);

    virtual void setUp(bool pressed);
    virtual void setDown(bool pressed);
    virtual void setLeft(bool pressed);
    virtual void setRight(bool pressed);

    virtual void setEnter(bool pressed);
    virtual void setEscape(bool pressed);
    virtual void setSpace(bool pressed);
    virtual void setTab(bool pressed);
    virtual void setBackspace(bool pressed);

    virtual void setLeftShift(bool pressed);
    virtual void setRightShift(bool pressed);
    virtual void setLeftCtrl(bool pressed);
    virtual void setRightCtrl(bool pressed);
    virtual void setLeftAlt(bool pressed);
    virtual void setRightAlt(bool pressed);

    virtual void setInsert(bool pressed);
    virtual void setDelete(bool pressed);
    virtual void setHome(bool pressed);
    virtual void setEnd(bool pressed);
    virtual void setPageUp(bool pressed);
    virtual void setPageDown(bool pressed);
  };
}
