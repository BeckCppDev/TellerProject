#pragma once

#include <Teller/Smooth/Easing.hpp>
#include <Teller/Units/Instant.hpp>
#include <Teller/Units/Time.hpp>

#include <vector>

namespace Teller
{
  namespace Internal
  {
    class Transition;
  }

  // 連続した値のセッターが返す変更の指示
  // smooth()を付けなければ、その文の終わりで即座に反映する
  class Change
  {
  public:
    // ライブラリの内部で使う
    Change(Internal::Transition& transition, double target);

    // ライブラリの内部で使う
    // 複数の値を同じ目標へ変える
    // 空のときは何も変えない
    Change(std::vector<Internal::Transition*> transitions, double target);

    ~Change();

    Change(const Change&) = delete;
    Change& operator=(const Change&) = delete;
    Change(Change&&) = delete;
    Change& operator=(Change&&) = delete;

    // 単位のない数値は秒として受け取る
    // 毎ループ同じ目標で呼んだときは変化を続ける
    // 途中で目標が変わったときや、変化の後に値がずれたときは、今の値から変化をやり直す
    // 時間が0のときは即座に反映する
    // 負の時間やNaNのように意味を成さない時間は、警告を出して何もしない
    // LoopCtrlがないときも、警告を出して何もしない
    void smooth(Seconds time, Easing easing = Easing::linear);

    // 存在しない番号はlinearとして扱う
    void smooth(Seconds time, int easingId);

    // 時間をかけずにすぐ反映する
    // .smooth(0)と同じで、LoopCtrlがないときは警告を出して何もしない
    void smooth(Instant);

  protected:
    // smooth()が時間かLoopCtrlの不足で何も変えなかったらtrue
    [[nodiscard]] bool isRejected() const noexcept
    {
      return rejected_;
    }

  private:
    std::vector<Internal::Transition*> transitions_;
    double target_;
    bool smoothed_ = false;
    bool rejected_ = false;
  };
}
