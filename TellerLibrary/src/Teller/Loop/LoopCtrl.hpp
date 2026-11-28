#pragma once

#include <Teller/Units/FramesPerSecond.hpp>

namespace Teller
{
  // LoopCtrl::getCycle()の戻り値
  // 何も付けずに使うと処理の周期になる
  struct LoopCycle
  {
    int logic = 0;
    int display = 0;

    constexpr operator int() const noexcept
    {
      return logic;
    }
  };

  // ループの最後でupdate()を呼ぶ
  // 1つのプログラムで作れるのは1つだけ
  // 2つ目を作ったときと周期に0以下を渡したときは、エラーの窓を出してプログラムを止める
  // 1つ目を破棄した後に作ったものも2つ目として扱う
  class LoopCtrl
  {
  public:
    // 処理と描画の周期は30fpsになる
    explicit LoopCtrl();

    // 描画の周期は処理の周期と同じになる
    explicit LoopCtrl(FramesPerSecond logic);

    // 描画の周期は、補間の仕組みができるまで使わず、処理の周期で描く
    explicit LoopCtrl(FramesPerSecond logic, FramesPerSecond display);

    virtual ~LoopCtrl();

    LoopCtrl(const LoopCtrl&) = delete;
    LoopCtrl& operator=(const LoopCtrl&) = delete;

    // quit()を呼ぶまでtrue
    // CloseBehavior::quitのWindowのバツを押したときもfalseになる
    [[nodiscard]] virtual bool isRunning() const;

    // 終了を予約し、isRunning()をfalseにする
    // その場では終了しない
    virtual void quit();

    // 確定した内容を描き、1周期分の音を送り、次の更新時刻まで待つ
    // 待った後に.smooth()の変化と時間を1周期分進め、OSからの通知を処理して入力を取り込む
    // 1周期以上遅れたときは遅れを取り戻さない
    virtual void update();

    // 作ったときに渡した周期を返す
    [[nodiscard]] virtual LoopCycle getCycle() const;

    // 起動してからの時間
    // TASの再現性のため、PCの時計ではなくupdate()を呼んだ回数から求める
    // intに収まらなくなった後は、intの最大値を返し続ける
    [[nodiscard]] virtual int getFrames() const;

    // 端数は切り捨てる
    [[nodiscard]] virtual int getMs() const;

    [[nodiscard]] virtual double getSec() const;
    [[nodiscard]] virtual double getMin() const;

  private:
    int logic_;
    int display_;
  };
}
