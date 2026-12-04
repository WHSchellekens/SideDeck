#pragma once

// The log-mel spectrogram Beat This! was trained on (its LogMelSpect, i.e.
// torchaudio's MelSpectrogram followed by log1p(1000 x)), so the model sees
// the same numbers on the phone:
//   22050 Hz mono, 1024-point periodic Hann window, hop 441 (50 frames/s),
//   centred frames with reflect padding, magnitude scaled by 1/sqrt(1024),
//   128 Slaney-scale triangular bands from 30 Hz to 11 kHz, no area norm.
// Host-tested against torchaudio's output in test/mel_frontend_test.cpp.

#include <algorithm>
#include <cmath>
#include <vector>

#include "dsp/transforms/FFT.h"

namespace mel {

constexpr int kSampleRate = 22050;
constexpr int kFft = 1024;
constexpr int kHop = 441;
constexpr int kBands = 128;
constexpr int kFps = kSampleRate / kHop; // 50
constexpr double kFMin = 30.0;
constexpr double kFMax = 11000.0;

namespace detail {

constexpr double kPi = 3.14159265358979323846;
constexpr double kFSp = 200.0 / 3.0;
constexpr double kMinLogHz = 1000.0;
constexpr double kMinLogMel = kMinLogHz / kFSp;

inline double logStep() { return std::log(6.4) / 27.0; }

inline double hzToMel(double hz) {
  return hz >= kMinLogHz ? kMinLogMel + std::log(hz / kMinLogHz) / logStep() : hz / kFSp;
}

inline double melToHz(double m) {
  return m >= kMinLogMel ? kMinLogHz * std::exp(logStep() * (m - kMinLogMel)) : kFSp * m;
}

// One triangle per band, stored as its first FFT bin and weights.
struct Band {
  int first = 0;
  std::vector<float> weights;
};

inline std::vector<Band> filterbank() {
  constexpr int bins = kFft / 2 + 1;
  std::vector<double> freqs(bins);
  for (int k = 0; k < bins; ++k) {
    // torch.linspace(0, sample_rate // 2, n_freqs)
    freqs[(size_t)k] = (double)(kSampleRate / 2) * (double)k / (double)(bins - 1);
  }
  const double mMin = hzToMel(kFMin);
  const double mMax = hzToMel(kFMax);
  std::vector<double> pts(kBands + 2);
  for (int i = 0; i < kBands + 2; ++i) {
    pts[(size_t)i] = melToHz(mMin + (mMax - mMin) * (double)i / (double)(kBands + 1));
  }
  std::vector<Band> bands(kBands);
  for (int m = 0; m < kBands; ++m) {
    const double lo = pts[(size_t)m];
    const double mid = pts[(size_t)m + 1];
    const double hi = pts[(size_t)m + 2];
    Band& b = bands[(size_t)m];
    b.first = -1;
    for (int k = 0; k < bins; ++k) {
      const double f = freqs[(size_t)k];
      const double down = (f - lo) / (mid - lo);
      const double up = (hi - f) / (hi - mid);
      const double w = std::max(0.0, std::min(down, up));
      if (w > 0.0) {
        if (b.first < 0) {
          b.first = k;
        }
        b.weights.resize((size_t)(k - b.first + 1), 0.0f);
        b.weights[(size_t)(k - b.first)] = (float)w;
      }
    }
    if (b.first < 0) {
      b.first = 0;
    }
  }
  return bands;
}

} // namespace detail

inline int frameCount(int samples) { return samples < 1 ? 0 : 1 + samples / kHop; }

// Frames x 128, row-major (frame by frame). Empty for less than kFft/2 + 1
// samples (the reflect padding needs them).
inline std::vector<float> logMel(const float* mono, int samples) {
  constexpr int pad = kFft / 2;
  if (!mono || samples <= pad) {
    return {};
  }
  const int frames = frameCount(samples);
  static const std::vector<detail::Band> bands = detail::filterbank();
  std::vector<double> window(kFft);
  for (int i = 0; i < kFft; ++i) {
    window[(size_t)i] = 0.5 - 0.5 * std::cos(2.0 * detail::kPi * (double)i / (double)kFft);
  }
  // torch.stft(center=True, pad_mode="reflect"): the edge sample is not repeated.
  auto sampleAt = [&](int j) -> double {
    if (j < 0) {
      j = -j;
    } else if (j >= samples) {
      j = 2 * (samples - 1) - j;
    }
    return (double)mono[j];
  };
  FFTReal fft(kFft);
  std::vector<double> in(kFft), re(kFft), im(kFft), mag(kFft / 2 + 1);
  const double norm = 1.0 / std::sqrt((double)kFft); // normalized="frame_length"
  std::vector<float> out((size_t)frames * kBands);
  for (int t = 0; t < frames; ++t) {
    const int start = t * kHop - pad;
    for (int i = 0; i < kFft; ++i) {
      in[(size_t)i] = sampleAt(start + i) * window[(size_t)i];
    }
    fft.forward(in.data(), re.data(), im.data());
    for (int k = 0; k <= kFft / 2; ++k) {
      mag[(size_t)k] = std::sqrt(re[(size_t)k] * re[(size_t)k] + im[(size_t)k] * im[(size_t)k]) * norm;
    }
    float* row = &out[(size_t)t * kBands];
    for (int m = 0; m < kBands; ++m) {
      const detail::Band& b = bands[(size_t)m];
      double acc = 0.0;
      for (size_t j = 0; j < b.weights.size(); ++j) {
        acc += (double)b.weights[j] * mag[(size_t)b.first + j];
      }
      row[m] = (float)std::log1p(1000.0 * acc);
    }
  }
  return out;
}

} // namespace mel
