/*************************************************************************

  Copyright 2011-2015 Ibrahim Sha'ath
  Copyright 2026 SideDeck contributors (qm-dsp FFT backend)

  This file is part of LibKeyFinder.

  LibKeyFinder is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  LibKeyFinder is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with LibKeyFinder.  If not, see <http://www.gnu.org/licenses/>.

*************************************************************************/

// FftAdapter on qm-dsp's FFTReal (kissfft) instead of FFTW, so SideDeck needs
// no extra FFT library. Same contract as upstream fftadapter.cpp: the forward
// transform is unscaled and, like FFTW's r2c, fills bins 0..n/2 (the rest read
// as 0); the inverse reads bins 0..n/2 and getOutput() is scaled by 1/n.

#include "fftadapter.h"

#include <cmath>
#include <vector>

#include "dsp/transforms/FFT.h"

namespace KeyFinder {

  class FftAdapterPrivate {
  public:
    explicit FftAdapterPrivate(unsigned int n)
        : fft((int)n), input(n, 0.0), real(n, 0.0), imag(n, 0.0) {}
    FFTReal fft;
    std::vector<double> input;
    std::vector<double> real;
    std::vector<double> imag;
  };

  FftAdapter::FftAdapter(unsigned int inFrameSize)
      : frameSize(inFrameSize), priv(new FftAdapterPrivate(inFrameSize)) {}

  FftAdapter::~FftAdapter() {
    delete priv;
  }

  unsigned int FftAdapter::getFrameSize() const {
    return frameSize;
  }

  void FftAdapter::setInput(unsigned int i, double real) {
    if (i >= frameSize) {
      std::ostringstream ss;
      ss << "Cannot set out-of-bounds sample (" << i << "/" << frameSize << ")";
      throw Exception(ss.str().c_str());
    }
    if (!std::isfinite(real)) {
      throw Exception("Cannot set sample to NaN");
    }
    priv->input[i] = real;
  }

  double FftAdapter::getOutputReal(unsigned int i) const {
    if (i >= frameSize) {
      std::ostringstream ss;
      ss << "Cannot get out-of-bounds sample (" << i << "/" << frameSize << ")";
      throw Exception(ss.str().c_str());
    }
    return priv->real[i];
  }

  double FftAdapter::getOutputImaginary(unsigned int i) const {
    if (i >= frameSize) {
      std::ostringstream ss;
      ss << "Cannot get out-of-bounds sample (" << i << "/" << frameSize << ")";
      throw Exception(ss.str().c_str());
    }
    return priv->imag[i];
  }

  double FftAdapter::getOutputMagnitude(unsigned int i) const {
    return std::sqrt(getOutputReal(i) * getOutputReal(i) +
                     getOutputImaginary(i) * getOutputImaginary(i));
  }

  void FftAdapter::execute() {
    priv->fft.forward(priv->input.data(), priv->real.data(), priv->imag.data());
    // FFTW's r2c writes only bins 0..n/2; match it.
    for (unsigned int i = frameSize / 2 + 1; i < frameSize; ++i) {
      priv->real[i] = 0.0;
      priv->imag[i] = 0.0;
    }
  }

  // ================================= INVERSE =================================

  class InverseFftAdapterPrivate {
  public:
    explicit InverseFftAdapterPrivate(unsigned int n)
        : fft((int)n), real(n / 2 + 1, 0.0), imag(n / 2 + 1, 0.0), output(n, 0.0) {}
    FFTReal fft;
    std::vector<double> real;
    std::vector<double> imag;
    std::vector<double> output;
  };

  InverseFftAdapter::InverseFftAdapter(unsigned int inFrameSize)
      : frameSize(inFrameSize), priv(new InverseFftAdapterPrivate(inFrameSize)) {}

  InverseFftAdapter::~InverseFftAdapter() {
    delete priv;
  }

  unsigned int InverseFftAdapter::getFrameSize() const {
    return frameSize;
  }

  void InverseFftAdapter::setInput(unsigned int i, double real, double imag) {
    if (i >= frameSize) {
      std::ostringstream ss;
      ss << "Cannot set out-of-bounds sample (" << i << "/" << frameSize << ")";
      throw Exception(ss.str().c_str());
    }
    if (!std::isfinite(real) || !std::isfinite(imag)) {
      throw Exception("Cannot set sample to NaN");
    }
    // Like FFTW's c2r, only the non-redundant half is used.
    if (i <= frameSize / 2) {
      priv->real[i] = real;
      priv->imag[i] = imag;
    }
  }

  double InverseFftAdapter::getOutput(unsigned int i) const {
    if (i >= frameSize) {
      std::ostringstream ss;
      ss << "Cannot get out-of-bounds sample (" << i << "/" << frameSize << ")";
      throw Exception(ss.str().c_str());
    }
    // FFTReal::inverse already scales by 1/n (upstream divides FFTW's output).
    return priv->output[i];
  }

  void InverseFftAdapter::execute() {
    priv->fft.inverse(priv->real.data(), priv->imag.data(), priv->output.data());
  }

}
