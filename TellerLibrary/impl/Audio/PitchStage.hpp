#pragma once

#include <array>
#include <memory>
#include <vector>

namespace smb
{
  class PitchShifter;
}

namespace Teller::Internal
{
  // 再生1つ分の、左右の音の高さを変える処理
  // 入れた音はdelayFramesだけ遅れて出る
  // 倍率がちょうど1の間は高さを変える計算を飛ばし、遅らせるだけにする
  class PitchStage
  {
  public:
    // 高さを変える計算は、この長さの音をまとめて処理する
    static constexpr int delayFrames = 2048;

    explicit PitchStage(double sampleRate);
    ~PitchStage();

    PitchStage(const PitchStage&) = delete;
    PitchStage& operator=(const PitchStage&) = delete;

    // inとoutは、左右を交互に並べたframesフレームのステレオ
    // factorは高さの倍率
    void process(const float* in, float* out, int frames, double factor);

    // 入れた音と計算の途中の値を消し、作ったときと同じ状態に戻す
    void reset();

  private:
    // フレーム1つ分の音が溜まるたびに呼ぶ
    void endFrame(double factor);

    double sampleRate_;

    // 左右ごとに、最近入れた音
    // 計算を始めるときに、前のフレームを処理し直せる長さを持つ
    std::array<std::vector<float>, 2> history_;

    // 左右ごとに、最後のフレームの計算で出来上がった音
    std::array<std::vector<float>, 2> shifted_;

    // 最初に高さを変えるときに作る
    std::array<std::unique_ptr<smb::PitchShifter>, 2> shifters_;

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
