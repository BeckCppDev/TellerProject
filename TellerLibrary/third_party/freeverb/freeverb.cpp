// Reverb model implementation
//
// Written by Jezar at Dreampoint, June 2000
// http://www.dreampoint.co.uk
// This code is public domain

// FreeverbのComponents(tuning.h、denormals.h、comb、allpass、revmodel)を、TellerLibrary向けに1つにまとめて書き換えたもの
// 書き換えた内容はREADME.md

#include <freeverb/freeverb.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace freeverb
{
  namespace
  {
    // 元のtuning.hの値
    // ここから下の長さは44100Hz向け
    constexpr float fixedGain = 0.015f;
    constexpr float scaleWet = 3.0f;
    constexpr float scaleDamp = 0.4f;
    constexpr float scaleRoom = 0.28f;
    constexpr float offsetRoom = 0.7f;
    constexpr float initialRoom = 0.5f;
    constexpr float initialDamp = 0.5f;
    constexpr float initialWet = 1.0f / scaleWet;
    constexpr float initialWidth = 1.0f;
    constexpr int stereoSpread = 23;
    constexpr std::array<int, 8> combTuning{ 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
    constexpr std::array<int, 4> allpassTuning{ 556, 441, 341, 225 };
    constexpr float allpassFeedback = 0.5f;
    constexpr double tuningSampleRate = 44100.0;

    // 44100Hz向けの長さを、sampleRateでの長さにする
    int scaled(int tuning, double sampleRate)
    {
      return (std::max)(1, static_cast<int>(tuning * sampleRate / tuningSampleRate + 0.5));
    }

    float peakOf(const std::vector<float>& buffer)
    {
      float result = 0.0f;
      for (float value : buffer)
      {
        result = (std::max)(result, std::fabs(value));
      }
      return result;
    }
  }

  Comb::Comb(int size)
    : buffer_(static_cast<std::size_t>(size), 0.0f)
  {
  }

  void Comb::mute()
  {
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
    filterStore_ = 0.0f;
  }

  void Comb::setDamp(float value)
  {
    damp1_ = value;
    damp2_ = 1.0f - value;
  }

  void Comb::setFeedback(float value)
  {
    feedback_ = value;
  }

  float Comb::peak() const
  {
    return (std::max)(peakOf(buffer_), std::fabs(filterStore_));
  }

  Allpass::Allpass(int size)
    : buffer_(static_cast<std::size_t>(size), 0.0f)
  {
  }

  void Allpass::mute()
  {
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
  }

  void Allpass::setFeedback(float value)
  {
    feedback_ = value;
  }

  float Allpass::peak() const
  {
    return peakOf(buffer_);
  }

  RevModel::RevModel(double sampleRate)
  {
    // 右は左より少しずらした長さにし、左右で違う響きにする
    for (int tuning : combTuning)
    {
      combL_.emplace_back(scaled(tuning, sampleRate));
      combR_.emplace_back(scaled(tuning + stereoSpread, sampleRate));
    }
    for (int tuning : allpassTuning)
    {
      allpassL_.emplace_back(scaled(tuning, sampleRate));
      allpassR_.emplace_back(scaled(tuning + stereoSpread, sampleRate));
      allpassL_.back().setFeedback(allpassFeedback);
      allpassR_.back().setFeedback(allpassFeedback);
    }

    // 右の方がstereoSpreadの分だけ長い
    longestCombSeconds_ = scaled(std::ranges::max(combTuning) + stereoSpread, sampleRate) / sampleRate;

    // 元のsetwet()、setwidth()、setdamp()を既定値で呼んだときと同じ値にする
    const float wet = initialWet * scaleWet;
    wet1_ = wet * (initialWidth / 2.0f + 0.5f);
    wet2_ = wet * ((1.0f - initialWidth) / 2.0f);
    damp_ = initialDamp * scaleDamp;
    setRoomSize(initialRoom);
  }

  void RevModel::mute()
  {
    for (std::size_t i = 0; i < combL_.size(); ++i)
    {
      combL_[i].mute();
      combR_[i].mute();
    }
    for (std::size_t i = 0; i < allpassL_.size(); ++i)
    {
      allpassL_[i].mute();
      allpassR_[i].mute();
    }
  }

  // 元のprocessreplace()
  void RevModel::process(const float* input, float* output, int frames)
  {
    for (int frame = 0; frame < frames; ++frame)
    {
      const float inputL = input[static_cast<std::size_t>(frame) * 2];
      const float inputR = input[static_cast<std::size_t>(frame) * 2 + 1];
      float outL = 0.0f;
      float outR = 0.0f;
      const float mono = (inputL + inputR) * gain_;

      // くし形フィルターを並べて足す
      for (std::size_t i = 0; i < combL_.size(); ++i)
      {
        outL += combL_[i].process(mono);
        outR += combR_[i].process(mono);
      }

      // オールパスフィルターに順に通す
      for (std::size_t i = 0; i < allpassL_.size(); ++i)
      {
        outL = allpassL_[i].process(outL);
        outR = allpassR_[i].process(outR);
      }

      output[static_cast<std::size_t>(frame) * 2] = outL * wet1_ + outR * wet2_;
      output[static_cast<std::size_t>(frame) * 2 + 1] = outR * wet1_ + outL * wet2_;
    }
  }

  void RevModel::setRoomSize(float value)
  {
    roomSize_ = (value * scaleRoom) + offsetRoom;
    update();
  }

  // 1周ごとにroomSize_倍になるので、seconds÷longestCombSeconds_周で1000分の1になる値にする
  void RevModel::setDecayTime(double seconds)
  {
    roomSize_ = static_cast<float>(std::pow(10.0, -3.0 * longestCombSeconds_ / seconds));
    update();
  }

  float RevModel::peak() const
  {
    float result = 0.0f;
    for (std::size_t i = 0; i < combL_.size(); ++i)
    {
      result = (std::max)({ result, combL_[i].peak(), combR_[i].peak() });
    }
    for (std::size_t i = 0; i < allpassL_.size(); ++i)
    {
      result = (std::max)({ result, allpassL_[i].peak(), allpassR_[i].peak() });
    }
    return result;
  }

  // freezeモードを外したので、元のupdate()のfreezeでない側だけを残す
  void RevModel::update()
  {
    gain_ = fixedGain;
    for (std::size_t i = 0; i < combL_.size(); ++i)
    {
      combL_[i].setFeedback(roomSize_);
      combR_[i].setFeedback(roomSize_);
      combL_[i].setDamp(damp_);
      combR_[i].setDamp(damp_);
    }
  }
}
