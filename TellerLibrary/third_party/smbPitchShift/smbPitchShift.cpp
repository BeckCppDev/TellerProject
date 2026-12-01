/****************************************************************************
*
* NAME: smbPitchShift.cpp
* VERSION: 1.2
* HOME URL: http://blogs.zynaptiq.com/bernsee
* KNOWN BUGS: none
*
* SYNOPSIS: Routine for doing pitch shifting while maintaining
* duration using the Short Time Fourier Transform.
*
* DESCRIPTION: The routine takes a pitchShift factor value which is between 0.5
* (one octave down) and 2. (one octave up). A value of exactly 1 does not change
* the pitch. numSampsToProcess tells the routine how many samples in indata[0...
* numSampsToProcess-1] should be pitch shifted and moved to outdata[0 ...
* numSampsToProcess-1]. The two buffers can be identical (ie. it can process the
* data in-place). fftFrameSize defines the FFT frame size used for the
* processing. Typical values are 1024, 2048 and 4096. It may be any value <=
* MAX_FRAME_LENGTH but it MUST be a power of 2. osamp is the STFT
* oversampling factor which also determines the overlap between adjacent STFT
* frames. It should at least be 4 for moderate scaling ratios. A value of 32 is
* recommended for best quality. sampleRate takes the sample rate for the signal 
* in unit Hz, ie. 44100 for 44.1 kHz audio. The data passed to the routine in 
* indata[] should be in the range [-1.0, 1.0), which is also the output range 
* for the data, make sure you scale the data accordingly (for 16bit signed integers
* you would have to divide (and multiply) by 32768). 
*
* COPYRIGHT 1999-2015 Stephan M. Bernsee <s.bernsee [AT] zynaptiq [DOT] com>
*
* 						The Wide Open License (WOL)
*
* Permission to use, copy, modify, distribute and sell this software and its
* documentation for any purpose is hereby granted without fee, provided that
* the above copyright notice and this license appear in all source copies. 
* THIS SOFTWARE IS PROVIDED "AS IS" WITHOUT EXPRESS OR IMPLIED WARRANTY OF
* ANY KIND. See http://www.dspguru.com/wol.htm for more information.
*
*****************************************************************************/ 

// smbPitchShift.cppのバージョン1.2をTellerLibrary向けに書き換えたもの
// 書き換えた内容はREADME.md

#include "smbPitchShift.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <numbers>
#include <utility>

namespace smb
{
  namespace
  {
    constexpr double pi = std::numbers::pi;
  }

  PitchShifter::PitchShifter(int fftFrameSize, int osamp, double sampleRate)
    : fftFrameSize_(fftFrameSize)
    , osamp_(osamp)
    , stepSize_(fftFrameSize / osamp)
    , freqPerBin_(sampleRate / fftFrameSize)
    , expct_(2.0 * pi * stepSize_ / fftFrameSize)
    , window_(static_cast<std::size_t>(fftFrameSize))
    , fftWorksp_(static_cast<std::size_t>(fftFrameSize) * 2)
    , lastPhase_(static_cast<std::size_t>(fftFrameSize / 2 + 1))
    , sumPhase_(static_cast<std::size_t>(fftFrameSize / 2 + 1))
    , outputAccum_(static_cast<std::size_t>(fftFrameSize) * 2)
    , anaFreq_(static_cast<std::size_t>(fftFrameSize))
    , anaMagn_(static_cast<std::size_t>(fftFrameSize))
    , synFreq_(static_cast<std::size_t>(fftFrameSize))
    , synMagn_(static_cast<std::size_t>(fftFrameSize))
  {
    // 元はフレームごとに求めていた
    for (int k = 0; k < fftFrameSize; ++k)
    {
      window_[k] = -0.5 * std::cos(2.0 * pi * k / fftFrameSize) + 0.5;
    }
  }

  void PitchShifter::reset()
  {
    std::ranges::fill(lastPhase_, 0.0f);
    std::ranges::fill(sumPhase_, 0.0);
    std::ranges::fill(outputAccum_, 0.0f);
  }

  void PitchShifter::processFrame(double pitchShift, const float* frame, float* out)
  {
    const int fftFrameSize2 = fftFrameSize_ / 2;

    // 窓を掛け、実部と虚部を交互に並べる
    for (int k = 0; k < fftFrameSize_; ++k)
    {
      fftWorksp_[2 * k] = static_cast<float>(frame[k] * window_[k]);
      fftWorksp_[2 * k + 1] = 0.0f;
    }

    // 分析
    fft(fftWorksp_.data(), -1);
    for (int k = 0; k <= fftFrameSize2; ++k)
    {
      const double real = fftWorksp_[2 * k];
      const double imag = fftWorksp_[2 * k + 1];

      const double magn = 2.0 * std::sqrt(real * real + imag * imag);
      const double phase = std::atan2(imag, real);

      // 前のフレームとの位相の差から、ビンの周波数で進む分を引く
      double tmp = phase - lastPhase_[k];
      lastPhase_[k] = static_cast<float>(phase);
      tmp -= k * expct_;

      // ±πの範囲に収める
      long qpd = static_cast<long>(tmp / pi);
      if (qpd >= 0)
      {
        qpd += qpd & 1;
      }
      else
      {
        qpd -= qpd & 1;
      }
      tmp -= pi * static_cast<double>(qpd);

      // ビンの周波数からのずれを求め、成分の本当の周波数にする
      tmp = osamp_ * tmp / (2.0 * pi);
      tmp = k * freqPerBin_ + tmp * freqPerBin_;

      anaMagn_[k] = static_cast<float>(magn);
      anaFreq_[k] = static_cast<float>(tmp);
    }

    // 高さを変える
    std::ranges::fill(synMagn_, 0.0f);
    std::ranges::fill(synFreq_, 0.0f);
    for (int k = 0; k <= fftFrameSize2; ++k)
    {
      const long index = static_cast<long>(k * pitchShift);
      if (index <= fftFrameSize2)
      {
        synMagn_[index] += anaMagn_[k];
        synFreq_[index] = static_cast<float>(anaFreq_[k] * pitchShift);
      }
    }

    // 合成
    for (int k = 0; k <= fftFrameSize2; ++k)
    {
      const double magn = synMagn_[k];

      // 成分の周波数を、ビンの周波数からのずれの位相に戻す
      double tmp = synFreq_[k];
      tmp -= k * freqPerBin_;
      tmp /= freqPerBin_;
      tmp = 2.0 * pi * tmp / osamp_;
      tmp += k * expct_;

      // 位相を積み上げる
      // 長く鳴らしても精度が落ちないよう、±πの範囲に戻す
      sumPhase_[k] = std::remainder(sumPhase_[k] + tmp, 2.0 * pi);
      const double phase = sumPhase_[k];

      fftWorksp_[2 * k] = static_cast<float>(magn * std::cos(phase));
      fftWorksp_[2 * k + 1] = static_cast<float>(magn * std::sin(phase));
    }

    // 負の周波数を0にする
    for (int k = fftFrameSize_ + 2; k < 2 * fftFrameSize_; ++k)
    {
      fftWorksp_[k] = 0.0f;
    }

    fft(fftWorksp_.data(), 1);

    // 窓を掛けて重ね合わせる
    // 元の倍率では高さを変えないときに1.5倍の大きさになるので、2/3を掛けて元の大きさにする
    const double scale = 2.0 / (fftFrameSize2 * osamp_) * 2.0 / 3.0;
    for (int k = 0; k < fftFrameSize_; ++k)
    {
      outputAccum_[k] += static_cast<float>(scale * window_[k] * fftWorksp_[2 * k]);
    }
    std::copy(outputAccum_.begin(), outputAccum_.begin() + stepSize_, out);

    // 重ね合わせの途中の値をずらす
    // 後ろ半分は書かないので、ずらした分には0が入る
    std::memmove(outputAccum_.data(), outputAccum_.data() + stepSize_, static_cast<std::size_t>(fftFrameSize_) * sizeof(float));
  }

  void PitchShifter::fft(float* fftBuffer, int sign) const
  {
    const long size = fftFrameSize_;

    // ビットを反転した順に並べ替える
    for (long i = 2; i < 2 * size - 2; i += 2)
    {
      long j = 0;
      for (long bitm = 2; bitm < 2 * size; bitm <<= 1)
      {
        if (i & bitm)
        {
          ++j;
        }
        j <<= 1;
      }
      if (i < j)
      {
        std::swap(fftBuffer[i], fftBuffer[j]);
        std::swap(fftBuffer[i + 1], fftBuffer[j + 1]);
      }
    }

    // 元はlog()で段の数を求めていた
    long stages = 0;
    for (long n = size; n > 1; n >>= 1)
    {
      ++stages;
    }

    long le = 2;
    for (long k = 0; k < stages; ++k)
    {
      le <<= 1;
      const long le2 = le >> 1;
      float ur = 1.0f;
      float ui = 0.0f;
      const float arg = static_cast<float>(pi / static_cast<double>(le2 >> 1));
      const float wr = static_cast<float>(std::cos(static_cast<double>(arg)));
      const float wi = static_cast<float>(sign * std::sin(static_cast<double>(arg)));
      for (long j = 0; j < le2; j += 2)
      {
        float* p1r = fftBuffer + j;
        float* p1i = p1r + 1;
        float* p2r = p1r + le2;
        float* p2i = p2r + 1;
        for (long i = j; i < 2 * size; i += le)
        {
          const float tr = *p2r * ur - *p2i * ui;
          const float ti = *p2r * ui + *p2i * ur;
          *p2r = *p1r - tr;
          *p2i = *p1i - ti;
          *p1r += tr;
          *p1i += ti;
          p1r += le;
          p1i += le;
          p2r += le;
          p2i += le;
        }
        const float tr = ur * wr - ui * wi;
        ui = ur * wi + ui * wr;
        ur = tr;
      }
    }
  }
}
