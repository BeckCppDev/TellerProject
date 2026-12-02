#pragma once

#include <Teller/Asset/AssetPath.hpp>
#include <Teller/Smooth/Change.hpp>
#include <Teller/Units/Color.hpp>
#include <Teller/Units/NoLimit.hpp>
#include <Teller/Units/Pixels.hpp>

#include <concepts>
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
    struct WindowAccess;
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
    // どちらかが0以下、NaN、無限大、intに収まらない値のときは、警告を出して幅640、高さ480にする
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

    // タイトルバーとタスクバーのアイコン
    // PNGだけを読み、パスの探し方はImageと同じ
    // open()の前に呼んだときは開いたときに付ける
    // 読めないときは警告を出して何もしない
    virtual void setIcon(AssetPath path);

    // タイトルバーと枠を除いた、ゲーム画面が映る部分の大きさ
    // open()の前と全画面の間は設定値を、それ以外は実際の値を返す
    [[nodiscard]] virtual int getWidth() const;
    [[nodiscard]] virtual int getHeight() const;

    // ウインドウの大きさだけを変え、ゲーム画面の大きさは変えない
    // ウインドウの中心は動かさない
    // 縦横比を固定している間は、もう一方の辺も合わせて変える
    // 0以下、NaN、無限大、intに収まらない値と、最小と最大の範囲外は警告を出して何もしない
    // open()の前は.smooth()を付けても即座に反映し、警告を出す
    virtual Change setWidth(Pixels width);
    virtual Change setHeight(Pixels height);

    // 最初は制限がなく、制限がないときは0を返す
    [[nodiscard]] virtual int getMinWidth() const;
    [[nodiscard]] virtual int getMinHeight() const;
    [[nodiscard]] virtual int getMaxWidth() const;
    [[nodiscard]] virtual int getMaxHeight() const;

    // 今の大きさが範囲外になるときは、中心を保って範囲に収める
    // 0以下、NaN、無限大、intに収まらない値と、最小と最大の食い違いは警告を出して何もしない
    // open()の前は.smooth()を付けても即座に反映し、警告を出す
    virtual Change setMinWidth(Pixels width);
    virtual Change setMinHeight(Pixels height);
    virtual Change setMaxWidth(Pixels width);
    virtual Change setMaxHeight(Pixels height);

    // 制限を外す
    virtual void setMinWidth(NoLimit);
    virtual void setMinHeight(NoLimit);
    virtual void setMaxWidth(NoLimit);
    virtual void setMaxHeight(NoLimit);

    // 幅÷高さを返す
    // 最初は固定しておらず、固定していないときは0を返す
    [[nodiscard]] virtual double getAspectRatio() const;

    // 比が合わないときは、はみ出した辺を縮め、中心は動かさない
    // 0以下は警告を出して何もしない
    // open()の前は.smooth()を付けても即座に反映し、警告を出す
    virtual Change setAspectRatio(int width, int height);

    // 固定を外す
    virtual void setAspectRatio(NoLimit);

    // ゲーム画面の背景
    // 最初はColor::black
    [[nodiscard]] virtual Color getBackgroundColor() const;

    // .smooth()では赤、緑、青をそれぞれ線形に変える
    // open()の前は.smooth()を付けても即座に反映し、警告を出す
    virtual Change setBackgroundColor(Color color);

    // scaleのときはゲーム画面の大きさを、expandのときはメインのディスプレイの大きさを返す
    [[nodiscard]] virtual int getScreenWidth() const;
    [[nodiscard]] virtual int getScreenHeight() const;

    // ゲーム画面の大きさだけを変え、ウインドウの大きさは変えない
    // expandのときと、0以下、NaN、無限大、intに収まらない値は、警告を出して何もしない
    // open()の前は.smooth()を付けても即座に反映し、警告を出す
    virtual Change setScreenWidth(Pixels width);
    virtual Change setScreenHeight(Pixels height);

    // ウインドウの中心の位置
    // メインのディスプレイの中央が0で、xは右、yは上が正
    // open()の前と全画面の間は設定値を、それ以外は実際の値を返す
    [[nodiscard]] virtual int getX() const;
    [[nodiscard]] virtual int getY() const;

    // NaN、無限大、intに収まらない値は警告を出して何もしない
    // open()の前は.smooth()を付けても即座に反映し、警告を出す
    virtual Change setX(Pixels x);
    virtual Change setY(Pixels y);

    // プレイヤーがウインドウの端を掴んで大きさを変えられるか
    // 最初はfalse
    [[nodiscard]] virtual bool isResizable() const;
    virtual void setResizable(bool resizable);
    // 番号などの数がtrueやfalseとして扱われないよう、bool以外を渡すとコンパイルエラーにする
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setResizable(T) = delete;

    // 最初はResize::scale
    [[nodiscard]] virtual Resize getResizeMode() const;
    virtual void setResizeMode(Resize mode);

    // タイトルバーと枠を表示するか
    // 最初はtrue
    [[nodiscard]] virtual bool isBordered() const;
    virtual void setBordered(bool bordered);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setBordered(T) = delete;

    // 最初はFullscreenMode::windowed
    // ウインドウに戻すと、全画面にする前のウインドウの中心の位置と大きさに戻る
    // 全画面の間の位置と大きさのセッターは、戻したときの中心の位置と大きさを変える
    [[nodiscard]] virtual FullscreenMode getFullscreen() const;
    virtual void setFullscreen(FullscreenMode mode);

    // 他のウインドウより常に手前に出すか
    // 最初はfalse
    [[nodiscard]] virtual bool isAlwaysOnTop() const;
    virtual void setAlwaysOnTop(bool alwaysOnTop);
    template <typename T>
      requires (!std::same_as<T, bool>)
    void setAlwaysOnTop(T) = delete;

    // 最初はCloseBehavior::quit
    [[nodiscard]] virtual CloseBehavior getCloseBehavior() const;
    virtual void setCloseBehavior(CloseBehavior behavior);

  private:
    friend struct Internal::WindowAccess;

    std::unique_ptr<Internal::WindowState> state_;
  };
}
