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

#pragma once

#include <vector>

namespace smb
{
  // 1チャンネル分のピッチの変更
  // 元の関数がstatic変数に持っていた状態を、インスタンスごとに持つ
  // 入力を溜める処理は呼び出し側が行い、fftFrameSizeの長さのフレームを1つずつ渡す
  // 出力はフレームの先頭の位置から始まるので、フレームの最後の入力からfftFrameSizeだけ遅れる
  class PitchShifter
  {
  public:
    // fftFrameSizeは2の累乗で、osampで割り切れること
    PitchShifter(int fftFrameSize, int osamp, double sampleRate);

    // 位相と、重ね合わせの途中の値を消す
    void reset();

    // frameからfftFrameSize個を読み、出来上がったfftFrameSize/osamp個をoutへ書く
    // 次の呼び出しには、fftFrameSize/osampだけ後ろから始まるフレームを渡す
    // pitchShiftは高さの倍率
    void processFrame(double pitchShift, const float* frame, float* out);

  private:
    // 元のsmbFft()
    // signは-1で変換、1で逆変換
    void fft(float* buffer, int sign) const;

    int fftFrameSize_;
    int osamp_;
    int stepSize_;
    double freqPerBin_;
    double expct_;

    // ハン窓
    std::vector<double> window_;

    std::vector<float> fftWorksp_;
    std::vector<float> lastPhase_;
    std::vector<double> sumPhase_;
    std::vector<float> outputAccum_;
    std::vector<float> anaFreq_;
    std::vector<float> anaMagn_;
    std::vector<float> synFreq_;
    std::vector<float> synMagn_;
  };
}
