#pragma once

#include <array>
#include <memory>
#include <vector>

namespace Teller::Internal
{
  class PitchShifter;

  // 再生1つ分の、左右の音の高さを変える処理
  // 入れた音はdelayFramesだけ遅れて出る
  // 倍率がちょうど1の間は高さを変える計算を飛ばし、遅らせるだけにする
  // 左右を和(ミッド)と差(サイド)に分けて高さを変える
  class PitchStage
  {
  public:
    // 高さを変える計算は、この長さの音をまとめて処理する
    static constexpr int delayFrames = 4096;

    PitchStage();
    ~PitchStage();

    PitchStage(const PitchStage&) = delete;
    PitchStage& operator=(const PitchStage&) = delete;

    // inとoutは、左右を交互に並べたframesフレームのステレオ
    // pitchはsetPitch()による高さの倍率で、すぐに使う
    // compensationは.keepPitch()で速度による高さの変化を打ち消す倍率で、入れた音と一緒に覚え、その音を速度を変えたときの値を使う
    void process(const float* in, float* out, int frames, double pitch, double compensation);

    // 入れた音と計算の途中の値を消し、作ったときと同じ状態に戻す
    void reset();

  private:
    // フレーム1つ分の音が溜まるたびに呼ぶ
    void endFrame(double factor);

    // history_のatから始まるフレームの高さを変えてshifted_に書く
    void shiftFrame(double factor, int at);

    // 左右ごとに、最近入れた音
    // 計算を始めるときに、前のフレームを処理し直せる長さを持つ
    std::array<std::vector<float>, 2> history_;

    // history_の音と同じ位置に置いた、その音のcompensation
    std::vector<double> compensations_;

    // 左右ごとに、最後のフレームの計算で出来上がった音
    std::array<std::vector<float>, 2> shifted_;

    // 最初に高さを変えるときに作る
    std::unique_ptr<PitchShifter> mid_;
    std::unique_ptr<PitchShifter> side_;

    std::vector<float> midFrame_;
    std::vector<float> sideFrame_;
    std::vector<float> midShifted_;
    std::vector<float> sideShifted_;

    // 次の音を書くhistory_の位置
    int writeAt_;

    // 高さを変える計算をしているか
    bool running_ = false;

    // 出す音のうち、高さを変えた音の割合
    // 計算を始めるときと止めるときに、急に切り替わってプツッと鳴らないよう少しずつ変える
    double mix_ = 0.0;
    double mixTarget_ = 0.0;
  };
}
