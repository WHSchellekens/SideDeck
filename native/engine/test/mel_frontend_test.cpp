// Host unit test for mel_frontend.hpp: the log-mel spectrogram must match what
// Beat This! computes with torchaudio (values below came from its LogMelSpect
// on the same signal), and the resampler must keep the band and drop aliases.
//
// Built and run by native/engine/CMakeLists.txt (ctest), with qm-dsp's FFT and
// kissfft in double precision (kiss_fft_scalar=double), as in the app.

#include "mel_frontend.hpp"
#include "resample.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int failures = 0;
constexpr double kPi = 3.14159265358979323846;

void expect(const char* what, bool ok, double got) {
  std::printf("%s %s (%.6f)\n", ok ? "ok  " : "FAIL", what, got);
  if (!ok) ++failures;
}

struct Pick {
  int frame;
  int band;
  float value;
};

// torchaudio (via beat_this.preprocessing.LogMelSpect) on the signal below.
const Pick kPicks[] = {
    {0, 0, 6.697395f},    {0, 20, 6.179864f},  {1, 5, 3.157606f},  {10, 30, 0.248449f},
    {10, 64, 0.027171f},  {25, 100, 4.988971f}, {50, 11, 3.546373f}, {50, 50, 3.668604f},
    {50, 127, 5.699506f}, {75, 90, 4.729134f},  {100, 3, 4.829308f}, {100, 64, 4.168122f},
};
const std::pair<int, double> kSums[] = {
    {0, 666.12771}, {1, 444.56583}, {33, 120.01493}, {50, 570.22953}, {100, 608.14878},
};

std::vector<float> testSignal() {
  const int n = 2 * mel::kSampleRate;
  std::vector<float> x((size_t)n);
  for (int i = 0; i < n; ++i) {
    const double t = (double)i / mel::kSampleRate;
    double v = 0.5 * std::sin(2 * kPi * 440 * t) + 0.3 * std::sin(2 * kPi * 3000 * t + 0.7) +
               0.2 * std::sin(2 * kPi * 60 * t);
    if (i % 11025 == 100) v += 0.8;
    x[(size_t)i] = (float)v;
  }
  return x;
}

// Level of a sine in a signal, by correlation over the middle half.
double toneLevel(const std::vector<float>& x, double hz, double rate) {
  double re = 0.0, im = 0.0;
  const size_t a = x.size() / 4, b = 3 * x.size() / 4;
  for (size_t i = a; i < b; ++i) {
    const double ph = 2 * kPi * hz * (double)i / rate;
    re += x[i] * std::cos(ph);
    im += x[i] * std::sin(ph);
  }
  return 2.0 * std::sqrt(re * re + im * im) / (double)(b - a);
}

} // namespace

int main() {
  const std::vector<float> x = testSignal();
  const std::vector<float> spec = mel::logMel(x.data(), (int)x.size());
  const int frames = (int)spec.size() / mel::kBands;
  expect("frame count is 1 + samples / 441", frames == 101, frames);

  double worst = 0.0;
  for (const Pick& p : kPicks) {
    const float got = spec[(size_t)p.frame * mel::kBands + (size_t)p.band];
    worst = std::max(worst, (double)std::fabs(got - p.value));
  }
  expect("matches torchaudio bin by bin", worst < 2e-3, worst);
  double worstSum = 0.0;
  for (const auto& s : kSums) {
    double sum = 0.0;
    for (int m = 0; m < mel::kBands; ++m) sum += spec[(size_t)s.first * mel::kBands + (size_t)m];
    worstSum = std::max(worstSum, std::fabs(sum - s.second) / s.second);
  }
  expect("matches torchaudio frame sums", worstSum < 1e-4, worstSum);

  // Resampler: 44.1 kHz -> 22.05 kHz keeps 1 kHz, removes 15 kHz (which plain
  // interpolation would fold down to 7.05 kHz).
  {
    const int src = 44100, dst = 22050;
    std::vector<float> in((size_t)src * 2);
    for (size_t i = 0; i < in.size(); ++i) {
      const double t = (double)i / src;
      in[i] = (float)(0.5 * std::sin(2 * kPi * 1000 * t) + 0.5 * std::sin(2 * kPi * 15000 * t));
    }
    SincResampler rs(src, dst);
    std::vector<float> out;
    for (size_t pos = 0; pos < in.size(); pos += 7000) {
      rs.push(in.data() + pos, std::min<size_t>(7000, in.size() - pos), out);
    }
    rs.finish(out);
    expect("resampled length", std::abs((long)out.size() - (long)in.size() / 2) <= 1, (double)out.size());
    expect("1 kHz passes at full level", std::fabs(toneLevel(out, 1000, dst) - 0.5) < 0.01,
           toneLevel(out, 1000, dst));
    expect("15 kHz does not alias to 7.05 kHz", toneLevel(out, 7050, dst) < 0.005,
           toneLevel(out, 7050, dst));
  }
  {
    // 48 kHz -> 22.05 kHz (a ratio that is not a whole number).
    const int src = 48000, dst = 22050;
    std::vector<float> in((size_t)src * 2);
    for (size_t i = 0; i < in.size(); ++i) {
      in[i] = (float)(0.5 * std::sin(2 * kPi * 3000 * (double)i / src));
    }
    SincResampler rs(src, dst);
    std::vector<float> out;
    rs.push(in.data(), in.size(), out);
    rs.finish(out);
    expect("48k: 3 kHz passes at full level", std::fabs(toneLevel(out, 3000, dst) - 0.5) < 0.01,
           toneLevel(out, 3000, dst));
  }

  if (failures != 0) {
    std::printf("%d failure(s)\n", failures);
    return EXIT_FAILURE;
  }
  std::printf("mel_frontend: all tests passed\n");
  return EXIT_SUCCESS;
}
