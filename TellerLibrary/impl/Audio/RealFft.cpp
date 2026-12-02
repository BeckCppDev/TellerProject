#include <Audio/RealFft.hpp>

#include <cmath>
#include <numbers>

namespace Teller::Internal
{
  namespace
  {
    std::complex<float> unit(double angle)
    {
      return { static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)) };
    }
  }

  RealFft::RealFft(int size)
    : size_(size)
    , half_(size / 2)
    , work_(static_cast<std::size_t>(size / 2))
    , reversed_(static_cast<std::size_t>(size / 2))
    , twiddles_(static_cast<std::size_t>(size / 4))
    , splits_(static_cast<std::size_t>(size / 2 + 1))
  {
    int bits = 0;
    while ((1 << bits) < half_)
    {
      ++bits;
    }
    for (int i = 0; i < half_; ++i)
    {
      int r = 0;
      for (int b = 0; b < bits; ++b)
      {
        r |= ((i >> b) & 1) << (bits - 1 - b);
      }
      reversed_[i] = r;
    }
    for (int i = 0; i < half_ / 2; ++i)
    {
      twiddles_[i] = unit(-2.0 * std::numbers::pi * i / half_);
    }
    for (int k = 0; k <= half_; ++k)
    {
      splits_[k] = unit(-2.0 * std::numbers::pi * k / size_);
    }
  }

  void RealFft::forward(const float* in, std::complex<float>* out)
  {
    for (int n = 0; n < half_; ++n)
    {
      work_[reversed_[n]] = { in[2 * n], in[2 * n + 1] };
    }
    transform(false);

    // 偶数番目の変換(even)と奇数番目の変換(odd)を取り出して組み直す
    for (int k = 0; k <= half_; ++k)
    {
      const std::complex<float> z = work_[k == half_ ? 0 : k];
      const std::complex<float> mirror = std::conj(work_[k == 0 ? 0 : half_ - k]);
      const std::complex<float> even = (z + mirror) * 0.5f;
      const std::complex<float> odd = (z - mirror) * std::complex<float>(0.0f, -0.5f);
      out[k] = even + splits_[k] * odd;
    }
  }

  void RealFft::inverse(const std::complex<float>* in, float* out)
  {
    for (int k = 0; k < half_; ++k)
    {
      const std::complex<float> x = in[k];
      const std::complex<float> mirror = std::conj(in[half_ - k]);
      const std::complex<float> even = x + mirror;
      const std::complex<float> odd = (x - mirror) * std::conj(splits_[k]);
      work_[reversed_[k]] = even + std::complex<float>(0.0f, 1.0f) * odd;
    }
    transform(true);
    for (int n = 0; n < half_; ++n)
    {
      out[2 * n] = work_[n].real();
      out[2 * n + 1] = work_[n].imag();
    }
  }

  // 基数2のFFT
  void RealFft::transform(bool inverse)
  {
    for (int length = 2; length <= half_; length *= 2)
    {
      const int stride = half_ / length;
      for (int start = 0; start < half_; start += length)
      {
        for (int i = 0; i < length / 2; ++i)
        {
          const std::complex<float> twiddle = inverse ? std::conj(twiddles_[i * stride]) : twiddles_[i * stride];
          const std::complex<float> a = work_[start + i];
          const std::complex<float> b = work_[start + i + length / 2] * twiddle;
          work_[start + i] = a + b;
          work_[start + i + length / 2] = a - b;
        }
      }
    }
  }
}
