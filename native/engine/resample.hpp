#pragma once

// Streaming windowed-sinc resampler for analysis audio. Beat This! was trained
// on audio resampled with soxr, so the analyzer must not fold the hi-hats
// above the new Nyquist back into the bands the model listens to (plain linear
// interpolation does). Blocks go in as they are decoded, so a whole track is
// never held at the source rate. Host-tested in test/resample_test.cpp.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

class SincResampler {
 public:
  // halfTaps input samples either side of each output sample; the cutoff sits
  // a little below the lower Nyquist so the transition band stays out of it.
  SincResampler(int srcRate, int dstRate, int halfTaps = 16)
      : step_((double)std::max(1, srcRate) / (double)std::max(1, dstRate)), h_(halfTaps) {
    const double fc = 0.5 * std::min(1.0, 1.0 / step_) * 0.94; // cycles per input sample
    const int taps = 2 * h_;
    table_.assign((size_t)(kPhases + 1) * (size_t)taps, 0.0f);
    for (int p = 0; p <= kPhases; ++p) {
      const double frac = (double)p / (double)kPhases;
      double sum = 0.0;
      float* row = &table_[(size_t)p * (size_t)taps];
      for (int k = 0; k < taps; ++k) {
        const double t = (double)(k - h_ + 1) - frac; // tap position minus output position
        const double x = 2.0 * fc * t;
        const double sinc = std::fabs(x) < 1e-12 ? 1.0 : std::sin(kPi * x) / (kPi * x);
        // Blackman window over [-h, h].
        const double u = (t + (double)h_) / (2.0 * (double)h_);
        const double w = u <= 0.0 || u >= 1.0
                             ? 0.0
                             : 0.42 - 0.5 * std::cos(2.0 * kPi * u) + 0.08 * std::cos(4.0 * kPi * u);
        const double v = 2.0 * fc * sinc * w;
        row[k] = (float)v;
        sum += v;
      }
      // Unity gain at DC for every phase.
      if (sum != 0.0) {
        for (int k = 0; k < taps; ++k) {
          row[k] = (float)((double)row[k] / sum);
        }
      }
    }
    // Zero history before the first sample.
    buf_.assign((size_t)h_, 0.0f);
    base_ = -(int64_t)h_;
  }

  // Appends the output samples whose taps are all available.
  void push(const float* in, size_t n, std::vector<float>& out) {
    buf_.insert(buf_.end(), in, in + n);
    produce(out);
  }

  // Flushes the tail, padding with silence.
  void finish(std::vector<float>& out) {
    const int64_t totalIn = base_ + (int64_t)buf_.size();
    buf_.insert(buf_.end(), (size_t)h_ + 1, 0.0f);
    // Only outputs that fall inside the real input.
    const int64_t lastOut = (int64_t)std::floor((double)(totalIn - 1) / step_);
    produce(out, lastOut);
  }

 private:
  static constexpr int kPhases = 256;
  static constexpr double kPi = 3.14159265358979323846;

  void produce(std::vector<float>& out, int64_t lastOut = INT64_MAX) {
    const int taps = 2 * h_;
    const int64_t end = base_ + (int64_t)buf_.size(); // one past the last input
    while (next_ <= lastOut) {
      const double x = (double)next_ * step_;
      int64_t i0 = (int64_t)std::floor(x);
      int p = (int)std::lround((x - (double)i0) * kPhases);
      if (p == kPhases) {
        p = 0;
        ++i0;
      }
      const int64_t first = i0 - h_ + 1;
      if (first + taps > end) {
        break;
      }
      const float* row = &table_[(size_t)p * (size_t)taps];
      const float* src = &buf_[(size_t)(first - base_)];
      float acc = 0.0f;
      for (int k = 0; k < taps; ++k) {
        acc += row[k] * src[k];
      }
      out.push_back(acc);
      ++next_;
    }
    // Drop input no future output needs.
    const int64_t keepFrom = (int64_t)std::floor((double)next_ * step_) - h_;
    if (keepFrom > base_ + 4096) {
      const size_t drop = (size_t)(keepFrom - base_);
      buf_.erase(buf_.begin(), buf_.begin() + (std::ptrdiff_t)drop);
      base_ += (int64_t)drop;
    }
  }

  double step_; // input samples per output sample
  int h_;
  std::vector<float> table_;
  std::vector<float> buf_;
  int64_t base_ = 0; // input index of buf_[0]
  int64_t next_ = 0; // next output index
};
