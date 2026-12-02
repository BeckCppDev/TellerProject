// Reverb model declaration
//
// Written by Jezar at Dreampoint, June 2000
// http://www.dreampoint.co.uk
// This code is public domain

// FreeverbのComponents(tuning.h、denormals.h、comb、allpass、revmodel)を、TellerLibrary向けに1つにまとめて書き換えたもの
// 書き換えた内容はREADME.md

#pragma once

#include <cmath>
#include <limits>
#include <vector>

namespace freeverb
{
  // 元のundenormaliseマクロ
  // 元のfloatのビットの読み替えは未定義動作なので、大きさで比べる
  // 計算の遅い非正規化数を0にする
  inline void undenormalise(float& sample)
  {
    if (std::fabs(sample) < (std::numeric_limits<float>::min)())
    {
      sample = 0.0f;
    }
  }

  // 元のcomb
  // ローパスフィルターを通して戻す、くし形フィルター
  class Comb
  {
  public:
    explicit Comb(int size);

    void mute();
    void setDamp(float value);
    void setFeedback(float value);

    // 元の書き方と同じく、速さのためにヘッダーに書く
    float process(float input)
    {
      float output = buffer_[bufferIndex_];
      undenormalise(output);

      filterStore_ = (output * damp2_) + (filterStore_ * damp1_);
      undenormalise(filterStore_);

      buffer_[bufferIndex_] = input + (filterStore_ * feedback_);

      if (++bufferIndex_ >= static_cast<int>(buffer_.size()))
      {
        bufferIndex_ = 0;
      }
      return output;
    }

    // バッファーと、持ち越す値の絶対値の最大
    [[nodiscard]] float peak() const;

  private:
    float feedback_ = 0.0f;
    float filterStore_ = 0.0f;
    float damp1_ = 0.0f;
    float damp2_ = 0.0f;
    std::vector<float> buffer_;
    int bufferIndex_ = 0;
  };

  // 元のallpass
  class Allpass
  {
  public:
    explicit Allpass(int size);

    void mute();
    void setFeedback(float value);

    float process(float input)
    {
      float bufferOut = buffer_[bufferIndex_];
      undenormalise(bufferOut);

      const float output = -input + bufferOut;
      buffer_[bufferIndex_] = input + (bufferOut * feedback_);

      if (++bufferIndex_ >= static_cast<int>(buffer_.size()))
      {
        bufferIndex_ = 0;
      }
      return output;
    }

    // バッファーの絶対値の最大
    [[nodiscard]] float peak() const;

  private:
    float feedback_ = 0.0f;
    std::vector<float> buffer_;
    int bufferIndex_ = 0;
  };

  // 元のrevmodel
  // ダンプ、ウェット、幅は元の既定値で固定し、ドライの音は出さない
  class RevModel
  {
  public:
    // tuning.hの44100Hz向けの長さを、sampleRateに合わせて伸縮する
    explicit RevModel(double sampleRate);

    void mute();

    // inputとoutputは、左右を交互に並べたframesフレームのステレオ
    // outputには残響の音だけを書く
    void process(const float* input, float* output, int frames);

    // 0から1で、大きいほど長く響く
    void setRoomSize(float value);

    // setRoomSize()の代わりに、一番長いくし形フィルターの響きが60dB小さくなるまでの秒数で長さを決める
    void setDecayTime(double seconds);

    // 全てのバッファーと持ち越す値の、絶対値の最大
    [[nodiscard]] float peak() const;

  private:
    void update();

    // 一番長いくし形フィルターを1周する秒数
    double longestCombSeconds_ = 0.0;

    float gain_ = 0.0f;
    float roomSize_ = 0.0f;
    float damp_ = 0.0f;
    float wet1_ = 0.0f;
    float wet2_ = 0.0f;

    std::vector<Comb> combL_;
    std::vector<Comb> combR_;
    std::vector<Allpass> allpassL_;
    std::vector<Allpass> allpassR_;
  };
}
