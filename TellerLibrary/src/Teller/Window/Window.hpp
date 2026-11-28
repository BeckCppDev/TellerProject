#pragma once

#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Pixels.hpp>

#include <memory>
#include <string>
#include <string_view>

namespace Teller
{
  enum class FullscreenMode
  {
    windowed,
    // 解像度を変えずに画面いっぱいに広げる
    borderless,
  };

  // ウインドウの大きさを変えたときの描画の動き
  enum class Resize
  {
    // ゲーム画面ごと拡大する
    // 縦横比が違うときは余白を黒い帯で塗る
    scale,
    // ゲーム画面は拡大せず、見える範囲を広げる
    expand,
  };

  // プレイヤーがバツを押したときの動き
  // どちらでもウインドウは閉じる
  enum class CloseBehavior
  {
    // LoopCtrl::quit()と同じく終了を予約する
    quit,
    keepRunning,
  };

  namespace Internal
  {
    struct WindowState;
  }

  // open()を呼ぶまで画面に出ない
  // セッターはopen()の前でも後でも呼べる
  class Window
  {
  public:
    // タイトルは決まった文になり、大きさは幅640、高さ480になる
    explicit Window();

    // 大きさは幅640、高さ480になる
    explicit Window(std::string_view title);

    // 幅と高さは、ゲーム画面とウインドウの両方の大きさになる
    // どちらかが0以下のときは、警告を出して幅640、高さ480にする
    explicit Window(std::string_view title, Pixels width, Pixels height);
    virtual ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // 既に開いているときは何もしない
    // 失敗したときはisOpen()がfalseのままになる
    // LoopCtrlがないときは、エラーの窓を出してプログラムを止める
    virtual void open();

    // 開いていないときは何もしない
    // 閉じた後もopen()で再び開ける
    // setCloseBehavior()によらず、プログラムは終了しない
    virtual void close();

    [[nodiscard]] virtual bool isOpen() const;

    [[nodiscard]] virtual std::string getTitle() const;
    virtual void setTitle(std::string_view title);

    // タイトルバーと枠を除いた、ゲーム画面が映る部分の大きさ
    // open()の前は設定値を、後は実際の値を返す
    [[nodiscard]] virtual int getWidth() const;
    [[nodiscard]] virtual int getHeight() const;

    // ウインドウの大きさだけを変え、ゲーム画面の大きさは変えない
    // ウインドウの中心は動かさない
    // 0以下は警告を出して何もしない
    // open()の前は.smooth()を付けても即座に反映し、警告を出す
    virtual Change setWidth(Pixels width);
    virtual Change setHeight(Pixels height);

    // scaleのときはゲーム画面の大きさを、expandのときはメインのディスプレイの大きさを返す
    [[nodiscard]] virtual int getScreenWidth() const;
    [[nodiscard]] virtual int getScreenHeight() const;

    // ゲーム画面の大きさだけを変え、ウインドウの大きさは変えない
    // expandのときと0以下は、警告を出して何もしない
    // open()の前は.smooth()を付けても即座に反映し、警告を出す
    virtual Change setScreenWidth(Pixels width);
    virtual Change setScreenHeight(Pixels height);

    // ウインドウの中心の位置
    // メインのディスプレイの中央が0で、xは右、yは上が正
    // open()の前は設定値を、後は実際の値を返す
    [[nodiscard]] virtual int getX() const;
    [[nodiscard]] virtual int getY() const;

    // open()の前は.smooth()を付けても即座に反映し、警告を出す
    virtual Change setX(Pixels x);
    virtual Change setY(Pixels y);

    // プレイヤーがウインドウの端を掴んで大きさを変えられるか
    // 最初はfalse
    [[nodiscard]] virtual bool isResizable() const;
    virtual void setResizable(bool resizable);

    // 最初はResize::scale
    [[nodiscard]] virtual Resize getResizeMode() const;
    virtual void setResizeMode(Resize mode);

    // タイトルバーと枠を表示するか
    // 最初はtrue
    [[nodiscard]] virtual bool isBordered() const;
    virtual void setBordered(bool bordered);

    // 最初はFullscreenMode::windowed
    [[nodiscard]] virtual FullscreenMode getFullscreen() const;
    virtual void setFullscreen(FullscreenMode mode);

    // 他のウインドウより常に手前に出すか
    // 最初はfalse
    [[nodiscard]] virtual bool isAlwaysOnTop() const;
    virtual void setAlwaysOnTop(bool alwaysOnTop);

    // 最初はCloseBehavior::quit
    [[nodiscard]] virtual CloseBehavior getCloseBehavior() const;
    virtual void setCloseBehavior(CloseBehavior behavior);

  private:
    std::unique_ptr<Internal::WindowState> state_;
  };
}
