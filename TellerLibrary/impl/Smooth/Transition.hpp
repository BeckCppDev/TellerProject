#pragma once

#include <Teller/Smooth/Easing.hpp>
#include <Teller/Units/Time.hpp>

#include <cstdint>
#include <functional>

namespace Teller::Internal
{
  // .smooth()で変える数値1つ分の状態
  // 作られている間は一覧に登録され、advanceTransitions()で進む
  class Transition
  {
  public:
    struct Handlers
    {
      std::function<double()> read;
      std::function<void(double)> apply;
      // falseのときは時間をかけずに反映する
      std::function<bool()> canSmooth;
      // 色のように複数の値を詰めた数値の補間に使い、空のときは線形に補間する
      // progressはイージング後の値で、outBackでは0から1の外に出る
      std::function<double(double from, double to, double progress)> mix;
    };

    explicit Transition(Handlers handlers);
    ~Transition();

    // 一覧にアドレスを登録するのでコピーと移動を禁止する
    Transition(const Transition&) = delete;
    Transition& operator=(const Transition&) = delete;
    Transition(Transition&&) = delete;
    Transition& operator=(Transition&&) = delete;

    void setNow(double target);

    // timeは0以上の有限の値で渡す
    // 時間をLoopCtrlの周期で数えるので、LoopCtrlがあるときだけ呼ぶ
    void smooth(double target, Seconds time, Easing easing);

    // 値はその時点のまま残る
    void cancel();

    // sourceの変化の続きを同じように進め、同じ時刻に目標へ着く
    // 先に値をsourceと同じにしておく
    void follow(const Transition& source);

    // .smooth()で動かしている間は行き先の値、それ以外は今の値を返す
    [[nodiscard]] double destination() const;

    // 1周期分進める
    void advance();

  private:
    Handlers handlers_;

    // 直前の.smooth()の目標を覚えているか
    bool hasTarget_ = false;
    bool running_ = false;
    double from_ = 0.0;
    double to_ = 0.0;
    Easing easing_ = Easing::linear;
    std::int64_t totalTicks_ = 0;
    std::int64_t elapsedTicks_ = 0;

    // 前の周期の反映後に読んだ値で、外から変えられたかを調べるのに使う
    double lastRead_ = 0.0;
  };

  // 変化している全ての値を1周期分進める
  void advanceTransitions();
}
